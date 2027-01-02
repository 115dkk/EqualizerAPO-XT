/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Unit tests for the ASIO wrapper's core: the sample codecs, the callback
	trampolines, the wrapper's state machine and per-switch data flow over
	the statically linked fake driver, the registry record, and the
	in-process engine adapter. No DLL is loaded and no registry key is
	touched; the fake driver is stepped on this thread.
*/

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <windows.h>
#include <timeapi.h>

#include "services/shell/UnelevatedLaunch.h"
#include "asio/AsioWrapper.h"
#include "asio/CallbackTrampolines.h"
#include "asio/DaemonProcessor.h"
#include "asio/DriverNameText.h"
#include "asio/InProcProcessor.h"
#include "asio/SampleCodec.h"
#include "asio/StreamEngineSetup.h"
#include "asio/StreamProcessor.h"
#include "asio/ThreadHostLink.h"
#include "asio/WasapiExclusiveTarget.h"
#include "asio/WaveFormat.h"
#include "asio/WrapperRecord.h"
#include "runtime/lifetime/ScopeExit.h"
#include "services/logging/Logging.h"
#include "Tests/AlignedMemoryGate.h"
#include "Tests/LowIntegrityPipeClient.h"
#include "Tests/AsioSupport/HostStub.h"
#include "Tests/AsioSupport/Rig.h"
#include "Tests/AsioSupport/LatencyMatch.h"
#include "Tests/AsioSupport/SampleOracle.h"
#include "Tests/AsioTests/FakeEndpointClient.h"
#include "Tests/FakeRegistry.h"
#include "Tests/FakeAsioDriver/FakeAsio.h"
#include "Tests/TestDirectory.h"
#include "../TestHarness.h"

using eapo::asio::AsioWrapper;
using eapo::asio::Direction;
using eapo::asio::IStreamProcessor;
using eapo::asio::Mode;
using eapo::asio::OpenReport;
using eapo::asio::Outcome;
using eapo::asio::PassthroughProcessor;
using eapo::asio::SampleCodec;
using eapo::asio::StreamFormat;
using eapo::asio::StreamOptions;
using eapo::asio::StreamStats;

namespace
{
	test::HarnessAccess harness;

	template<typename Predicate>
	bool waitUntil(Predicate predicate, DWORD timeoutMs)
	{
		const ULONGLONG deadline = GetTickCount64() + timeoutMs;
		for (;;)
		{
			if (predicate())
				return true;
			if (GetTickCount64() >= deadline)
				return false;
			Sleep(1);
		}
	}

	// {C0FFEE00-1111-4222-8333-444455556666}: the CLSID the tests build wrappers under.
	constexpr GUID testWrapperClsid = {0xc0ffee00, 0x1111, 0x4222, {0x83, 0x33, 0x44, 0x44, 0x55, 0x55, 0x66, 0x66}};
	const wchar_t* const testTargetClsid = L"{B7E3A9F4-52C1-4D0B-8A6E-1F9C3D5E7B21}";

	// A processor that multiplies by a gain and follows a script of outcomes.
	class ScriptedProcessor final : public IStreamProcessor
	{
	public:
		float gain = 0.5f;
		bool mutateOnFailure = false;
		std::vector<Outcome> script;           // consumed per process() call, any direction
		OpenReport::Status openStatus = OpenReport::Status::Ok;
		uint32_t extraLatency = 0;
		uint32_t engineLatency[eapo::asio::directionCount] = {0, 0};   // what engineLatencyFrames() answers
		bool throwOnOpen = false;
		bool throwUnknownOnOpen = false;
		FakeAsioDriver* enterCallbackFrom = nullptr;
		ASIOCallbacks* enteredCallback = nullptr;
		bool callbackEntered = false;
		unsigned opens = 0, closes = 0, calls = 0;
		StreamFormat openedWith;

		OpenReport open(const StreamFormat& format, const StreamOptions&) override
		{
			opens++;
			openedWith = format;
			if (enterCallbackFrom != nullptr)
			{
				enteredCallback = enterCallbackFrom->callbackSetForTesting();
				callbackEntered = eapo::asio::CallbackTrampolines::testEnter(enteredCallback);
			}
			if (throwOnOpen)
				throw std::runtime_error("scripted open exception");
			if (throwUnknownOnOpen)
				throw 7;
			OpenReport report;
			report.status = openStatus;
			if (openStatus != OpenReport::Status::Ok)
			{
				std::memcpy(report.message, "scripted failure", 17);
				return report;
			}
			for (unsigned slot = 0; slot < eapo::asio::directionCount; slot++)
			{
				const unsigned channels = format.channels[slot];
				storage_[slot].assign(static_cast<size_t>(channels) * format.frames, 0.0);
				planes_[slot].resize(channels);
				for (unsigned c = 0; c < channels; c++)
					planes_[slot][c] = storage_[slot].data() + static_cast<size_t>(c) * format.frames;
			}
			report.extraLatencyFrames = extraLatency;
			return report;
		}

		double** planes(Direction direction) noexcept override
		{
			return planes_[eapo::asio::slotOf(direction)].empty() ? nullptr : planes_[eapo::asio::slotOf(direction)].data();
		}

		Outcome process(Direction direction) noexcept override
		{
			const unsigned index = calls++;
			if (index < script.size() && script[index] != Outcome::Processed)
			{
				if (mutateOnFailure)
				{
					for (double& sample : storage_[eapo::asio::slotOf(direction)])
						sample *= static_cast<double>(gain);
				}
				return script[index];
			}
			const unsigned slot = static_cast<unsigned>(direction);
			for (double& sample : storage_[slot])
				sample *= static_cast<double>(gain);
			return Outcome::Processed;
		}

		void close() noexcept override
		{
			closes++;
		}

		uint32_t engineLatencyFrames(Direction direction) const noexcept override
		{
			return engineLatency[eapo::asio::slotOf(direction)];
		}

	private:
		std::vector<double> storage_[eapo::asio::directionCount];
		std::vector<double*> planes_[eapo::asio::directionCount];
	};

	using ScriptedRig = asiotest::Rig<ScriptedProcessor>;
	constexpr asiotest::RigOptions manualRig = {
		.entry = testWrapperClsid, .host = asiotest::HostLifetime::ReleaseBeforeWrapper, .matchSampleType = true,
		.openChannels = false, .initialize = false, .stopAndDispose = false
	};

	class ObservedThreadHostLink final : public eapo::asio::IHostLink
	{
	public:
		std::unique_ptr<eapo::ipc::RingProducer> open(const StreamFormat& format, const StreamOptions& options,
			OpenReport& report) override
		{
			auto producer = link_.open(format, options, report);
			observed = producer.get();
			return producer;
		}

		void close(std::unique_ptr<eapo::ipc::RingProducer> producer) noexcept override
		{
			observed = nullptr;
			link_.close(std::move(producer));
		}

		eapo::ipc::RingProducer* observed = nullptr;

	private:
		eapo::asio::ThreadHostLink link_;
	};

	std::vector<ASIOBufferInfo> outputInfos(long count)
	{
		std::vector<ASIOBufferInfo> infos(static_cast<size_t>(count));
		for (long i = 0; i < count; i++)
		{
			infos[static_cast<size_t>(i)].isInput = ASIOFalse;
			infos[static_cast<size_t>(i)].channelNum = i;
		}
		return infos;
	}

	std::vector<float> decode(const SampleCodec& codec, const std::vector<unsigned char>& bytes)
	{
		std::vector<double> decoded(bytes.size() / codec.bytesPerSample);
		codec.toDouble(bytes.data(), decoded.data(), static_cast<unsigned>(decoded.size()));
		std::vector<float> samples(decoded.size());
		for (size_t i = 0; i < decoded.size(); i++)
			samples[i] = static_cast<float>(decoded[i]);
		return samples;
	}

	std::vector<unsigned char> captured(IFakeAsioControl* control, long channel)
	{
		const unsigned char* data = nullptr;
		unsigned long bytes = 0;
		control->capturedOutput(channel, &data, &bytes);
		return std::vector<unsigned char>(data, data + bytes);
	}

	std::vector<unsigned char> supplied(IFakeAsioControl* control, long channel)
	{
		const unsigned char* data = nullptr;
		unsigned long bytes = 0;
		control->suppliedInput(channel, &data, &bytes);
		return std::vector<unsigned char>(data, data + bytes);
	}

	std::vector<double> oracleDecoded(long type, const std::vector<unsigned char>& bytes)
	{
		const size_t sampleBytes = asiotest::oracle::bytesPerSample(type);
		harness.require(sampleBytes != 0 && bytes.size() % sampleBytes == 0, "oracle input has whole supported samples");
		std::vector<double> values(bytes.size() / sampleBytes);
		asiotest::oracle::decode(type, bytes.data(), values.data(), values.size());
		return values;
	}

	std::vector<unsigned char> oracleEncoded(long type, const std::vector<double>& values)
	{
		const size_t sampleBytes = asiotest::oracle::bytesPerSample(type);
		harness.require(sampleBytes != 0, "oracle output has a supported sample type");
		std::vector<unsigned char> bytes(values.size() * sampleBytes);
		asiotest::oracle::encode(type, values.data(), bytes.data(), values.size());
		return bytes;
	}

	void expectExactBytes(const std::vector<unsigned char>& actual, const std::vector<unsigned char>& expected,
		const std::string& label)
	{
		harness.requireEqual(actual.size(), expected.size(), label + " byte count");
		harness.expect(actual == expected, label);
	}

	// Applies the codec round trip the host's float takes before the wrapper
	// sees it, so expectations quantize the same way the buffers do.
	float quantized(const SampleCodec& codec, float value)
	{
		unsigned char bytes[8] = {};
		const double source = static_cast<double>(value);
		double back = 0.0;
		codec.fromDouble(&source, bytes, 1);
		codec.toDouble(bytes, &back, 1);
		return static_cast<float>(back);
	}

	constexpr long loopbackTestFrames = 16;
	long loopbackRampFrames = loopbackTestFrames;

	float loopbackRampValue(uint64_t period, long channel, long frame)
	{
		return static_cast<float>(period + 1) / 1024.0f
			+ static_cast<float>(channel + 1) / 8192.0f
			+ static_cast<float>(frame + 1) / 1048576.0f;
	}

	void writeLoopbackRamp(asiotest::HostStub& host, long index)
	{
		SampleCodec codec;
		eapo::asio::findSampleCodec(ASIOSTInt32LSB, codec);
		std::array<double, 64> samples = {};
		const uint64_t period = static_cast<uint64_t>(host.switches() - 1);
		for (const ASIOBufferInfo& info : host.infos())
		{
			if (info.isInput != ASIOFalse || info.buffers[index] == nullptr)
				continue;
			for (long frame = 0; frame < loopbackRampFrames; frame++)
				samples[static_cast<size_t>(frame)] = loopbackRampValue(period, info.channelNum, frame);
			codec.fromDouble(samples.data(), info.buffers[index], static_cast<unsigned>(loopbackRampFrames));
		}
	}

	struct LoopbackRun
	{
		std::vector<float> input;
		std::vector<float> output;
		unsigned long hostSwitches = 0;
		unsigned long targetOutputReadyCalls = 0;
	};

	// The first input is the existing copy of physical output 0. The next
	// three must match outputs 1..3 byte for byte, even with the EQ running.
	void expectLoopbackPairs(const asiotest::HostStub& host, long frames)
	{
		harness.require(host.switches() > 2, "several application periods reached the loopback pairs");
		for (long channel = 1; channel <= 3; channel++)
		{
			std::vector<double> expected(static_cast<size_t>(host.switches()) * frames, 0.0);
			for (unsigned long period = 1; period < host.switches(); period++)
			{
				for (long frame = 0; frame < frames; frame++)
					expected[static_cast<size_t>(period) * frames + frame] = loopbackRampValue(period - 1, channel, frame);
			}
			expectExactBytes(host.inputRecord(static_cast<size_t>(channel)), oracleEncoded(ASIOSTInt32LSB, expected),
				"EQ ASIO Loopback In " + std::to_string(channel) + " starts silent and returns the exact previous ramp");
		}
	}

	LoopbackRun runLoopback(unsigned mode, bool outputReady, bool resampling = false, bool pairs = false)
	{
		const long frames = resampling ? 64 : loopbackTestFrames;
		const long periods = resampling ? 80 : 4;
		loopbackRampFrames = frames;
		FakeAsioConfig config;
		config.inputChannels = 0;
		config.outputChannels = 1;
		config.sampleType = ASIOSTInt32LSB;
		config.maxSize = 16384;
		StreamOptions options;
		options.processInput = false;
		options.allowResampling = resampling;
		options.mode = Mode::Sync;
		options.loopback = mode;
		options.loopbackChannels = pairs ? 3u : 0u;
		asiotest::HostStub::Options hostOptions;
		hostOptions.outputSeed = 0;
		hostOptions.callOutputReady = outputReady;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		rig.processor->gain = 0.5f;
		rig.host->openChannels(pairs ? 4 : 1, pairs ? 4 : 1);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize loopback stream");
		if (resampling)
			harness.requireEqual(rig.wrapper->setSampleRate(44100.0), ASE_OK, "select the loopback application rate");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, frames), ASE_OK, "create loopback buffers");
		rig.host->onSwitch = &writeLoopbackRamp;
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start loopback stream");
		harness.requireEqual(rig.control()->pump(periods), S_OK, "pump loopback stream");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop loopback stream");
		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		LoopbackRun result;
		result.input = decode(codec, rig.host->inputRecord(0));
		result.output = decode(codec, captured(rig.control(), 0));
		result.hostSwitches = rig.host->switches();
		result.targetOutputReadyCalls = rig.counters().outputReadyCalls;
		if (pairs)
			expectLoopbackPairs(*rig.host, frames);
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose loopback buffers");
		return result;
	}

	LoopbackRun runPipelinedLoopback(unsigned mode, bool pairs = false)
	{
		constexpr uint32_t periods = 6;
		loopbackRampFrames = loopbackTestFrames;
		test::TestDirectory directory(L"AsioLoopbackPipelined");
		const std::wstring configPath = directory.trackFile(L"config.txt");
		{
			std::ofstream config(configPath);
			harness.require(static_cast<bool>(config), "open the pipelined loopback configuration");
			config << "Preamp: -6.020599913279624 dB\n";
		}

		FakeAsioConfig config;
		config.inputChannels = 0;
		config.outputChannels = 1;
		config.sampleType = ASIOSTInt32LSB;
		StreamOptions options;
		options.processInput = false;
		options.mode = Mode::Pipelined;
		options.loopback = mode;
		options.loopbackChannels = pairs ? 3u : 0u;
		options.configPath = configPath;
		asiotest::HostStub::Options hostOptions;
		hostOptions.outputSeed = 0;
		auto link = std::make_unique<ObservedThreadHostLink>();
		ObservedThreadHostLink* const observedLink = link.get();
		auto processor = std::make_unique<eapo::asio::DaemonProcessor>(std::move(link));
		ScriptedRig rig(manualRig, config, options, hostOptions, std::move(processor));
		rig.host->openChannels(pairs ? 4 : 1, pairs ? 4 : 1);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize pipelined loopback stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, loopbackTestFrames), ASE_OK,
			"create pipelined loopback buffers");
		harness.require(observedLink->observed != nullptr, "the pipelined engine host exposes its ring");
		rig.host->onSwitch = &writeLoopbackRamp;
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start pipelined loopback stream");
		for (uint32_t sequence = 1; sequence <= periods; sequence++)
		{
			harness.requireEqual(rig.control()->pump(1), S_OK, "pump one pipelined loopback period");
			harness.require(waitUntil([&]() {
				return observedLink->observed != nullptr
					&& observedLink->observed->completed(Direction::Output, sequence);
			}, 10000), "the pipelined engine completes before the next target period");
		}
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop pipelined loopback stream");
		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		LoopbackRun result;
		result.input = decode(codec, rig.host->inputRecord(0));
		result.output = decode(codec, captured(rig.control(), 0));
		result.hostSwitches = rig.host->switches();
		result.targetOutputReadyCalls = rig.counters().outputReadyCalls;
		if (pairs)
			expectLoopbackPairs(*rig.host, loopbackTestFrames);
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose pipelined loopback buffers");
		directory.removeAll();
		return result;
	}

	void expectBeforeConfigLoopback(const LoopbackRun& run, long frames, const std::string& label)
	{
		harness.requireEqual(run.input.size(), static_cast<size_t>(run.hostSwitches) * static_cast<size_t>(frames),
			label + " records every application input block");
		bool correct = true;
		SampleCodec codec;
		eapo::asio::findSampleCodec(ASIOSTInt32LSB, codec);
		for (unsigned long period = 0; period < run.hostSwitches; period++)
		{
			for (long frame = 0; frame < frames; frame++)
			{
				const float expected = period == 0 ? 0.0f
					: quantized(codec, loopbackRampValue(period - 1, 0, frame));
				correct = correct && std::fabs(run.input[static_cast<size_t>(period * frames + frame)] - expected) < 1e-7f;
			}
		}
		harness.expect(correct, label + " returns the previous application output and starts silent");
	}

	void expectAfterConfigLoopback(const LoopbackRun& run, const std::string& label)
	{
		harness.requireEqual(run.input.size(), static_cast<size_t>(run.hostSwitches * loopbackTestFrames),
			label + " records every application input block");
		harness.requireEqual(run.output.size(), static_cast<size_t>(run.hostSwitches * loopbackTestFrames),
			label + " records every target output block");
		bool followsTarget = true;
		bool targetHasHalfGain = true;
		SampleCodec codec;
		eapo::asio::findSampleCodec(ASIOSTInt32LSB, codec);
		for (unsigned long period = 0; period < run.hostSwitches; period++)
		{
			for (long frame = 0; frame < loopbackTestFrames; frame++)
			{
				const size_t inputIndex = static_cast<size_t>(period * loopbackTestFrames + frame);
				const float expected = period == 0 ? 0.0f
					: run.output[static_cast<size_t>((period - 1) * loopbackTestFrames + frame)];
				followsTarget = followsTarget && std::fabs(run.input[inputIndex] - expected) < 1e-7f;
				const float raw = quantized(codec, loopbackRampValue(period, 0, frame));
				targetHasHalfGain = targetHasHalfGain
					&& std::fabs(run.output[static_cast<size_t>(period * loopbackTestFrames + frame)] - raw * 0.5f) < 1e-6f;
			}
		}
		harness.expect(followsTarget, label + " returns the previous target output and starts silent");
		harness.expect(targetHasHalfGain, label + " observes the configured half gain");
	}

	void expectPipelinedAfterConfigLoopback(const LoopbackRun& run, const std::string& label)
	{
		harness.requireEqual(run.input.size(), static_cast<size_t>(run.hostSwitches * loopbackTestFrames),
			label + " records every application input block");
		harness.requireEqual(run.output.size(), static_cast<size_t>(run.hostSwitches * loopbackTestFrames),
			label + " records every target output block");
		bool followsTarget = true;
		bool targetKeepsOneBuffer = true;
		SampleCodec codec;
		eapo::asio::findSampleCodec(ASIOSTInt32LSB, codec);
		for (unsigned long period = 0; period < run.hostSwitches; period++)
		{
			for (long frame = 0; frame < loopbackTestFrames; frame++)
			{
				const size_t index = static_cast<size_t>(period * loopbackTestFrames + frame);
				const float loopbackExpected = period == 0 ? 0.0f
					: run.output[static_cast<size_t>((period - 1) * loopbackTestFrames + frame)];
				followsTarget = followsTarget && std::fabs(run.input[index] - loopbackExpected) < 1e-7f;
				const float targetExpected = period == 0 ? 0.0f
					: quantized(codec, quantized(codec, loopbackRampValue(period - 1, 0, frame)) * 0.5f);
				targetKeepsOneBuffer = targetKeepsOneBuffer
					&& std::fabs(run.output[index] - targetExpected) < 1e-7f;
			}
		}
		harness.expect(followsTarget, label + " returns exactly the previous target output and starts silent");
		harness.expect(targetKeepsOneBuffer,
			label + " target output is the processed application block from one period earlier");
	}

	// ---- codecs ----

	TEST_CASE(AsioTests, testHelperLaunchDropsTheAdministratorToken)
	{
		int shellCalls = 0;
		int plainCalls = 0;
		const auto shell = [&]() { ++shellCalls; return false; };
		const auto plain = [&]() { ++plainCalls; return true; };
		harness.expectTrue(!winutil::chooseUnelevatedLaunch([]() { return true; }, shell, plain),
			"elevated helper uses shell launch and propagates failure");
		harness.expectTrue(shellCalls == 1 && plainCalls == 0,
			"missing shell never falls back to elevated launch");
		harness.expectTrue(winutil::chooseUnelevatedLaunch([]() { return false; }, shell, plain),
			"unelevated helper uses plain launch");
		harness.expectTrue(shellCalls == 1 && plainCalls == 1, "each launch chooses one token path");
	}

	TEST_CASE(AsioTests, testHelperUsesTheShellTokenEvenWhenTheShellIsElevated)
	{
		using winutil::HelperLaunch;
		const auto withShell = winutil::helperLaunch(true, true);
		harness.expectTrue(withShell == HelperLaunch::ShellToken, "an existing shell supplies the helper token regardless of elevation");
		harness.expectTrue(withShell != HelperLaunch::CallerToken, "an elevated caller never supplies the helper token");
		const auto withoutShell = winutil::helperLaunch(true, false);
		harness.expectTrue(withoutShell == HelperLaunch::Refuse, "missing shell refuses elevated helper");
		harness.expectTrue(withoutShell != HelperLaunch::CallerToken, "missing shell never uses caller token");
		for (bool found : {false, true})
		{
			const auto plain = winutil::helperLaunch(false, found);
			harness.expectTrue(plain == HelperLaunch::CallerToken, "unelevated caller uses its own token regardless of shell");
			harness.expectTrue(plain != HelperLaunch::ShellToken, "unelevated caller does not need the shell token");
		}
	}

	TEST_CASE(AsioTests, testCodecRoundTrips)
	{
		const long types[] = {
			ASIOSTInt16LSB, ASIOSTInt16MSB, ASIOSTInt24LSB, ASIOSTInt24MSB, ASIOSTInt32LSB, ASIOSTInt32MSB,
			ASIOSTFloat32LSB, ASIOSTFloat32MSB, ASIOSTFloat64LSB, ASIOSTFloat64MSB,
			ASIOSTInt32LSB16, ASIOSTInt32LSB18, ASIOSTInt32LSB20, ASIOSTInt32LSB24,
			ASIOSTInt32MSB16, ASIOSTInt32MSB18, ASIOSTInt32MSB20, ASIOSTInt32MSB24
		};
		const double probe[] = {0.0, 0.5, -0.5, 0.999, -1.0, 0.123456, -0.000123, 1.5, -2.0};
		for (long type : types)
		{
			SampleCodec codec;
			harness.require(eapo::asio::findSampleCodec(type, codec), "codec exists for type " + std::to_string(type));
			harness.expectEqual(codec.type, type, "codec reports its own type");
			std::vector<unsigned char> bytes(codec.bytesPerSample * 9);
			double back[9] = {};
			codec.fromDouble(probe, bytes.data(), 9);
			codec.toDouble(bytes.data(), back, 9);
			const double tolerance = type == ASIOSTInt16LSB || type == ASIOSTInt16MSB
				|| type == ASIOSTInt32LSB16 || type == ASIOSTInt32MSB16 ? 1.0 / 32768.0 : 1.0 / 131072.0;
			const bool floating = type == ASIOSTFloat32LSB || type == ASIOSTFloat32MSB
				|| type == ASIOSTFloat64LSB || type == ASIOSTFloat64MSB;
			for (int i = 0; i < 9; i++)
			{
				double expected = probe[i];
				// Integer types clamp at full scale; float types carry
				// over-range values through untouched.
				if (!floating && expected > 1.0)
					expected = 1.0;
				if (!floating && expected < -1.0)
					expected = -1.0;
				harness.expectNear(back[i], expected, tolerance,
					"type " + std::to_string(type) + " round-trips sample " + std::to_string(i));
			}
		}

		SampleCodec dsd;
		harness.expectFalse(eapo::asio::findSampleCodec(ASIOSTDSDInt8LSB1, dsd), "DSD has no codec");
		harness.expectFalse(eapo::asio::findSampleCodec(12345, dsd), "an unknown type has no codec");
	}

	TEST_CASE(AsioTests, testPcmDepthFollowsTheTargetSampleTypes)
	{
		struct DepthCase
		{
			long type;
			unsigned bits;
		};
		const DepthCase cases[] = {
			{ASIOSTInt16LSB, 16}, {ASIOSTInt16MSB, 16},
			{ASIOSTInt24LSB, 24}, {ASIOSTInt24MSB, 24},
			{ASIOSTInt32LSB, 32}, {ASIOSTInt32MSB, 32},
			{ASIOSTFloat32LSB, 0}, {ASIOSTFloat32MSB, 0},
			{ASIOSTFloat64LSB, 0}, {ASIOSTFloat64MSB, 0},
			{ASIOSTInt32LSB16, 16}, {ASIOSTInt32LSB18, 18},
			{ASIOSTInt32LSB20, 20}, {ASIOSTInt32LSB24, 24},
			{ASIOSTInt32MSB16, 16}, {ASIOSTInt32MSB18, 18},
			{ASIOSTInt32MSB20, 20}, {ASIOSTInt32MSB24, 24}
		};
		for (const DepthCase& depthCase : cases)
		{
			harness.expectEqual(eapo::asio::coarsestPcmBits(0, depthCase.type), depthCase.bits,
				"sample type " + std::to_string(depthCase.type) + " maps to its PCM depth");
		}

		unsigned mixedBits = 0;
		for (long type : {ASIOSTInt32LSB, ASIOSTFloat32LSB, ASIOSTInt24MSB, ASIOSTInt16LSB})
			mixedBits = eapo::asio::coarsestPcmBits(mixedBits, type);
		harness.expectEqual(mixedBits, 16u, "mixed output channels use the smallest integer depth and ignore float");
		harness.expectEqual(eapo::asio::coarsestPcmBits(24, ASIOSTFloat64MSB), 24u,
			"a float channel does not erase an integer channel's depth");

		StreamFormat format;
		format.sampleRate = 48000.0;
		format.frames = 64;
		format.channels[0] = 2;
		format.channels[1] = 2;
		format.outputPcmBits = 24;
		const EngineSetup output = eapo::asio::streamEngineSetup(format, Direction::Output, L"");
		const EngineSetup input = eapo::asio::streamEngineSetup(format, Direction::Input, L"");
		harness.expectEqual(output.outputPcmBits, 24u, "the output engine receives the target PCM depth");
		harness.expectEqual(input.outputPcmBits, 0u, "the input engine does not receive an output PCM depth");
	}

	TEST_CASE(AsioTests, testCodecMatchesIndependentOracle)
	{
		const long types[] = {
			ASIOSTInt16LSB, ASIOSTInt24LSB, ASIOSTInt32LSB, ASIOSTFloat32LSB, ASIOSTFloat64LSB
		};
		asiotest::HostStub::Options options;
		options.fullPrecision = true;
		asiotest::HostStub signal(options);
		for (long type : types)
		{
			std::vector<double> values = {
				0.0, 1.0, -1.0, 1.5, -1.5,
				std::nextafter(1.0, 0.0), std::nextafter(1.0, 2.0),
				std::nextafter(-1.0, 0.0), std::nextafter(-1.0, -2.0)
			};
			unsigned validBits = 0;
			if (type == ASIOSTInt16LSB)
				validBits = 16;
			else if (type == ASIOSTInt24LSB)
				validBits = 24;
			else if (type == ASIOSTInt32LSB)
				validBits = 32;
			if (validBits != 0)
			{
				const double step = 1.0 / static_cast<double>(UINT64_C(1) << (validBits - 1));
				values.insert(values.end(), {step, -step, 0.5 * step, -0.5 * step,
					1.5 * step, -1.5 * step, 2.5 * step, -2.5 * step});
			}
			for (size_t i = 0; i < 4096; i++)
				values.push_back(signal.outputValue(static_cast<long>(i & 1), i));

			SampleCodec codec;
			harness.require(eapo::asio::findSampleCodec(type, codec),
				"the oracle sweep has a product codec for type " + std::to_string(type));
			const size_t byteCount = values.size() * codec.bytesPerSample;
			std::vector<unsigned char> productBytes(byteCount);
			std::vector<unsigned char> oracleBytes(byteCount);
			codec.fromDouble(values.data(), productBytes.data(), static_cast<unsigned>(values.size()));
			asiotest::oracle::encode(type, values.data(), oracleBytes.data(), values.size());
			harness.expect(productBytes == oracleBytes,
				"the product encoder matches the independent oracle for type " + std::to_string(type));

			std::vector<double> productValues(values.size());
			std::vector<double> oracleValues(values.size());
			codec.toDouble(oracleBytes.data(), productValues.data(), static_cast<unsigned>(productValues.size()));
			asiotest::oracle::decode(type, oracleBytes.data(), oracleValues.data(), oracleValues.size());
			harness.expect(productValues == oracleValues,
				"the product decoder matches the independent oracle for type " + std::to_string(type));
		}
	}

	TEST_CASE(AsioTests, testCodecKeepsEveryRepresentableSourceBit)
	{
		const auto integerCodesSurvive = [](long type, const std::vector<int32_t>& codes, unsigned bytesPerSample) {
			SampleCodec codec;
			if (!eapo::asio::findSampleCodec(type, codec))
				return false;
			std::vector<unsigned char> source(codes.size() * bytesPerSample);
			for (size_t i = 0; i < codes.size(); i++)
			{
				const uint32_t raw = static_cast<uint32_t>(codes[i]);
				std::memcpy(&source[i * bytesPerSample], &raw, bytesPerSample);
			}
			std::vector<double> values(codes.size());
			std::vector<unsigned char> encoded(source.size());
			codec.toDouble(source.data(), values.data(), static_cast<unsigned>(values.size()));
			codec.fromDouble(values.data(), encoded.data(), static_cast<unsigned>(values.size()));
			return source == encoded;
		};

		std::vector<int32_t> int32Codes = {0, 1, -1, INT32_MAX, INT32_MIN};
		for (uint64_t i = 0; i < 4096; i++)
		{
			const int64_t code = static_cast<int64_t>(INT32_MIN)
				+ static_cast<int64_t>(i * UINT32_MAX / 4095);
			int32Codes.push_back(static_cast<int32_t>(code));
		}
		harness.expect(integerCodesSurvive(ASIOSTInt32LSB, int32Codes, 4),
			"every sampled Int32LSB code survives decode and encode unchanged");
		harness.expect(integerCodesSurvive(ASIOSTInt24LSB,
			{0, 1, -1, 0x007fffff, static_cast<int32_t>(0xff800000u)}, 3),
			"the Int24LSB edge codes survive decode and encode unchanged");
		harness.expect(integerCodesSurvive(ASIOSTInt16LSB,
			{0, 1, -1, 0x00007fff, static_cast<int32_t>(0xffff8000u)}, 2),
			"the Int16LSB edge codes survive decode and encode unchanged");

		SampleCodec float64;
		harness.require(eapo::asio::findSampleCodec(ASIOSTFloat64LSB, float64), "the Float64LSB codec exists");
		const double float64Values[] = {
			0.0, -0.0, std::numeric_limits<double>::denorm_min(), 1.5,
			std::bit_cast<double>(UINT64_C(0x3fffffffffffffff))
		};
		std::array<unsigned char, sizeof(float64Values)> sourceBytes = {};
		std::array<unsigned char, sizeof(float64Values)> encodedBytes = {};
		std::memcpy(sourceBytes.data(), float64Values, sizeof(float64Values));
		double decoded[sizeof(float64Values) / sizeof(float64Values[0])] = {};
		float64.toDouble(sourceBytes.data(), decoded, static_cast<unsigned>(std::size(decoded)));
		float64.fromDouble(decoded, encodedBytes.data(), static_cast<unsigned>(std::size(decoded)));
		harness.expect(sourceBytes == encodedBytes,
			"Float64LSB keeps denormal, over-range and full-mantissa values bit for bit");
	}

	TEST_CASE(AsioTests, testCodecEncodesIntegerNaNAsZero)
	{
		const long types[] = {ASIOSTInt16LSB, ASIOSTInt24LSB, ASIOSTInt32LSB};
		const double value = std::numeric_limits<double>::quiet_NaN();
		for (long type : types)
		{
			SampleCodec codec;
			harness.require(eapo::asio::findSampleCodec(type, codec),
				"the NaN test has a codec for type " + std::to_string(type));
			std::array<unsigned char, 4> bytes = {0xcd, 0xcd, 0xcd, 0xcd};
			codec.fromDouble(&value, bytes.data(), 1);
			bool zero = true;
			for (unsigned i = 0; i < codec.bytesPerSample; i++)
				zero = zero && bytes[i] == 0;
			harness.expect(zero, "NaN encodes as zero for integer type " + std::to_string(type));
		}
	}

	// The WASAPI target's pure parts: which containers are tried in which
	// order, what buffer sizes it offers, and the byte shuffles between the
	// ASIO planes and the device's interleaved block.
	TEST_CASE(AsioTests, testWasapiTargetPolicy)
	{
		namespace wasapi = eapo::asio::wasapi;

		// The endpoint's own format leads; the fixed list follows without repeats.
		WAVEFORMATEXTENSIBLE sixteen = wasapi::makeFormat(wasapi::Container{ASIOSTInt16LSB, 16, 16, false}, 2, 48000, 3);
		std::vector<wasapi::Container> order = wasapi::containerCandidates(&sixteen.Format, sizeof(sixteen));
		harness.require(order.size() == 4, "four containers are tried for a 16-bit device format");
		harness.expectEqual(order[0].asioType, static_cast<long>(ASIOSTInt16LSB), "the device's own container comes first");
		harness.expectEqual(order[1].asioType, static_cast<long>(ASIOSTFloat32LSB), "float follows");
		harness.expectEqual(order[2].asioType, static_cast<long>(ASIOSTInt32LSB), "then 32 bit");
		harness.expectEqual(order[3].asioType, static_cast<long>(ASIOSTInt24LSB), "then packed 24; 16 bit is not repeated");

		WAVEFORMATEXTENSIBLE twentyFour = wasapi::makeFormat(wasapi::Container{ASIOSTInt32LSB24, 32, 24, false}, 2, 96000, 3);
		order = wasapi::containerCandidates(&twentyFour.Format, sizeof(twentyFour));
		harness.require(order.size() == 4, "four containers for a 24-in-32 device format");
		harness.expectEqual(order[0].asioType, static_cast<long>(ASIOSTInt32LSB), "24 valid bits in 32 uses the left-justified ASIO container");
		harness.expectEqual(order[3].asioType, static_cast<long>(ASIOSTInt16LSB), "16 bit closes the list");

		for (unsigned validBits : {16u, 20u, 24u, 32u})
		{
			const auto pcm = wasapi::makeFormat({ASIOSTInt32LSB, 32, validBits, false}, 2, 48000, 3);
			const auto candidates = wasapi::containerCandidates(&pcm.Format, sizeof(pcm));
			harness.expectEqual(candidates.front().asioType, static_cast<long>(ASIOSTInt32LSB), "every 32-bit PCM container has the same ASIO alignment");
			harness.expectEqual(candidates.front().validBits, validBits, "the device's valid bit count is preserved");
		}

		order = wasapi::containerCandidates(nullptr, 0);
		harness.expectEqual(order.size(), static_cast<size_t>(4), "no device format: the fixed list alone");
		harness.expectEqual(order[0].asioType, static_cast<long>(ASIOSTFloat32LSB), "which starts with float");

		WAVEFORMATEX plain = {};
		plain.wFormatTag = WAVE_FORMAT_PCM;
		plain.nChannels = 2;
		plain.nSamplesPerSec = 44100;
		plain.wBitsPerSample = 24;
		order = wasapi::containerCandidates(&plain, sizeof(plain));
		harness.expectEqual(order[0].asioType, static_cast<long>(ASIOSTInt24LSB), "a plain 24-bit PCM header is packed 24");

		// Audit #467 TD-52: the blob occupies this exact allocation, so reading
		// any WAVEFORMATEXTENSIBLE field would cross its end under ASan.
		auto shortBlob = std::make_unique<unsigned char[]>(sizeof(WAVEFORMATEX));
		std::memset(shortBlob.get(), 0, sizeof(WAVEFORMATEX));
		auto* shortExtensible = reinterpret_cast<WAVEFORMATEX*>(shortBlob.get());
		shortExtensible->wFormatTag = WAVE_FORMAT_EXTENSIBLE;
		shortExtensible->wBitsPerSample = 32;
		shortExtensible->cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
		eapo::asio::waveformat::Container shortDescription;
		harness.expectFalse(eapo::asio::waveformat::containerOf(shortExtensible, sizeof(WAVEFORMATEX), shortDescription),
			"an extensible tag in a short blob is rejected without reading extension fields");

		// The extensible format a container becomes.
		harness.expectEqual(static_cast<int>(twentyFour.Format.nBlockAlign), 8, "24 in 32 on two channels is 8 bytes a frame");
		harness.expectEqual(static_cast<int>(twentyFour.Samples.wValidBitsPerSample), 24, "valid bits carried into the header");
		harness.expectTrue(twentyFour.SubFormat == KSDATAFORMAT_SUBTYPE_PCM, "integer containers are PCM");
		WAVEFORMATEXTENSIBLE floating = wasapi::makeFormat(wasapi::Container{ASIOSTFloat32LSB, 32, 32, true}, 8, 48000, 0x63f);
		harness.expectTrue(floating.SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, "float is IEEE float");
		harness.expectEqual(static_cast<unsigned long>(floating.dwChannelMask), 0x63ful, "the channel mask is passed through");
		harness.expectEqual(floating.Format.nAvgBytesPerSec, 48000u * 32u, "bytes per second follow the layout");

		// Buffer sizes: the device's own smallest power of two is preferred;
		// down to an eighth of it the device runs at that size and serves
		// several buffers per period.
		wasapi::BufferPolicy policy = wasapi::bufferPolicy(144);       // 3 ms at 48 kHz
		harness.expectEqual(policy.preferredSize, 256L, "3 ms at 48 kHz prefers 256 frames, the smallest the device takes");
		harness.expectEqual(policy.minSize, 32L, "and offers down to an eighth of it");
		harness.expectEqual(policy.maxSize, 2048L, "up to 2048");
		harness.expectEqual(policy.granularity, -1L, "in powers of two");
		policy = wasapi::bufferPolicy(96);
		harness.expectEqual(policy.preferredSize, 128L, "2 ms at 48 kHz prefers 128");
		harness.expectEqual(policy.minSize, 32L, "never below 32");
		policy = wasapi::bufferPolicy(0);
		harness.expectEqual(policy.preferredSize, 32L, "no minimum prefers 32");
		harness.expectEqual(policy.minSize, 32L, "and offers 32");
		policy = wasapi::bufferPolicy(4000);
		harness.expectEqual(policy.preferredSize, 4096L, "a huge minimum is honoured");
		harness.expectEqual(policy.minSize, 512L, "an eighth of it is the smallest offered");
		harness.expectEqual(policy.maxSize, 4096L, "and the maximum follows it up");
		const unsigned minPeriod48 = wasapi::framesFromHns(30000, 48000);
		harness.expectEqual(minPeriod48, 144u, "a 3 ms minimum is 144 frames at 48 kHz");
		harness.expectEqual(wasapi::bufferPolicy(minPeriod48).preferredSize, 256L, "the 48 kHz minimum prefers 256 frames");
		const unsigned minPeriod96 = wasapi::framesFromHns(30000, 96000);
		harness.expectEqual(minPeriod96, 288u, "the same 3 ms minimum is 288 frames at 96 kHz");
		harness.expectEqual(wasapi::bufferPolicy(minPeriod96).preferredSize, 512L, "the 96 kHz minimum prefers 512 frames");
		harness.expectEqual(wasapi::bufferPolicy(minPeriod96).minSize, 64L, "and offers down to 64");

		// The device period a buffer opens with, in buffers.
		harness.expectEqual(wasapi::initialBridge(256, 256), 1u, "the preferred size needs no bridge");
		harness.expectEqual(wasapi::initialBridge(1024, 256), 1u, "nor does a larger buffer");
		harness.expectEqual(wasapi::initialBridge(128, 256), 2u, "a game's 128 on a 3 ms device: two buffers per 256-frame period");
		harness.expectEqual(wasapi::initialBridge(64, 256), 4u, "64: four");
		harness.expectEqual(wasapi::initialBridge(32, 256), 8u, "32: eight, the cap");
		harness.expectEqual(wasapi::initialBridge(96, 256), 3u, "a buffer that does not divide it rounds up to cover the period");
		harness.expectEqual(wasapi::initialBridge(0, 256), 1u, "no buffer, no bridge");
		for (unsigned minPeriod : {0u, 96u, 144u, 288u, 4000u})
		{
			const wasapi::BufferPolicy offered = wasapi::bufferPolicy(minPeriod);
			for (long frames = offered.minSize; frames <= offered.preferredSize; frames *= 2)
			{
				const unsigned bridge = wasapi::initialBridge(frames, offered.preferredSize);
				harness.expectTrue(bridge <= wasapi::bridgeCap && static_cast<long>(bridge) * frames >= offered.preferredSize,
					"every offered size reaches the device minimum within the cap: " + std::to_string(frames) + " over " + std::to_string(minPeriod));
			}
		}

		// Frames and 100 ns units.
		harness.expectEqual(wasapi::framesFromHns(30000, 48000), 144u, "3 ms at 48 kHz is 144 frames");
		harness.expectEqual(wasapi::framesFromHns(100000, 44100), 441u, "10 ms at 44.1 kHz is 441 frames");
		harness.expectEqual(wasapi::framesFromHns(26667, 96000), 256u, "26667 hns at 96 kHz is 256 frames, to nearest");
		harness.expectEqual(wasapi::framesFromHns(30000, 44100), 132u, "3 ms at 44.1 kHz is 132 frames, to nearest");
		harness.expectEqual(wasapi::hnsFromFrames(144, 48000), 30000LL, "144 frames at 48 kHz is 3 ms");
		harness.expectEqual(wasapi::hnsFromFrames(441, 44100), 100000LL, "441 frames at 44.1 kHz is 10 ms");
		harness.expectEqual(wasapi::framesFromHns(wasapi::hnsFromFrames(256, 96000), 96000), 256u, "frames survive the round trip");

		// Capture packets retain only what fits while the whole packet is released.
		wasapi::CapturePlan capturePlan = wasapi::planCapturePacket(32, 128, 64);
		harness.expectEqual(capturePlan.dropFromQueue, static_cast<size_t>(0), "a fitting capture packet drops nothing");
		harness.expectEqual(capturePlan.copyFrames, static_cast<size_t>(64), "a fitting capture packet is copied whole");
		capturePlan = wasapi::planCapturePacket(96, 128, 64);
		harness.expectEqual(capturePlan.dropFromQueue, static_cast<size_t>(32), "capture overflow drops exactly the excess");
		harness.expectEqual(capturePlan.copyFrames, static_cast<size_t>(64), "capture overflow still copies the packet");
		capturePlan = wasapi::planCapturePacket(48, 128, 256);
		harness.expectEqual(capturePlan.dropFromQueue, static_cast<size_t>(48), "an oversized packet drops the queued frames");
		harness.expectEqual(capturePlan.copyFrames, static_cast<size_t>(128), "an oversized packet copies one capacity");

		// Interleaving, every container width.
		for (unsigned bytes : {2u, 3u, 4u})
		{
			const unsigned channels = 3, frames = 5;
			std::vector<std::vector<unsigned char>> planes(channels, std::vector<unsigned char>(static_cast<size_t>(frames) * bytes));
			for (unsigned c = 0; c < channels; c++)
				for (size_t i = 0; i < planes[c].size(); i++)
					planes[c][i] = static_cast<unsigned char>(c * 64 + i);
			std::vector<const void*> in(channels);
			// planes is a vector of vectors: planes[c] is an element, not an
			// offset from one object (cppcheck 2.22 false positive).
			for (unsigned c = 0; c < channels; c++)
				// cppcheck-suppress objectIndex
				in[c] = planes[c].data();
			std::vector<unsigned char> block(static_cast<size_t>(frames) * channels * bytes);
			wasapi::interleave(in.data(), channels, bytes, frames, block.data());
			bool laidOut = true;
			for (unsigned f = 0; f < frames; f++)
				for (unsigned c = 0; c < channels; c++)
					for (unsigned b = 0; b < bytes; b++)
						laidOut = laidOut && block[(static_cast<size_t>(f) * channels + c) * bytes + b] == static_cast<unsigned char>(c * 64 + f * bytes + b);
			harness.expectTrue(laidOut, "interleave lays frames out channel by channel at " + std::to_string(bytes) + " bytes");
			std::vector<std::vector<unsigned char>> back(channels, std::vector<unsigned char>(static_cast<size_t>(frames) * bytes));
			std::vector<void*> out(channels);
			for (unsigned c = 0; c < channels; c++)
				// cppcheck-suppress objectIndex
				out[c] = back[c].data();
			wasapi::deinterleave(block.data(), channels, bytes, frames, out.data());
			harness.expectTrue(back == planes, "deinterleave restores the planes at " + std::to_string(bytes) + " bytes");
		}

		harness.expectTrue(wasapi::endpointId(false, L"{abc}") == L"{0.0.0.00000000}.{abc}", "a playback endpoint id");
		harness.expectTrue(wasapi::endpointId(true, L"{abc}") == L"{0.0.1.00000000}.{abc}", "a recording endpoint id");

		// A target with no endpoint refuses init with a message, and answers
		// nothing else, without touching the device stack.
		eapo::asio::WasapiExclusiveTarget empty(L"", L"");
		harness.expectEqual(static_cast<int>(empty.init(nullptr)), static_cast<int>(ASIOFalse), "no endpoint: init fails");
		char message[124] = {};
		empty.getErrorMessage(message);
		harness.expectTrue(std::strlen(message) > 0, "and says why");
		long ins = 1, outs = 1;
		harness.expectEqual(empty.getChannels(&ins, &outs), static_cast<ASIOError>(ASE_NotPresent), "channels are not present before init");
		const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		eapo::asio::WasapiExclusiveTarget missing(L"{00000000-0000-0000-0000-000000000000}", L"");
		harness.expectEqual(static_cast<int>(missing.init(nullptr)), static_cast<int>(ASIOFalse), "an endpoint that does not exist: init fails");
		missing.getErrorMessage(message);
		harness.expectTrue(std::strstr(message, "not present") != nullptr || std::strstr(message, "enumerator") != nullptr,
			std::string("naming the missing endpoint: ") + message);
		if (SUCCEEDED(com))
			CoUninitialize();
	}

	// The WASAPI target's stream decisions, taken out of the stream thread:
	// the bridge calibration, the capture queue, the output staging and the
	// judgement of a device that went away, fed synthetic numbers.
	TEST_CASE(AsioTests, testWasapiStreamParts)
	{
		namespace wasapi = eapo::asio::wasapi;
		const uint64_t period = 2666666;     // 128 frames at 48 kHz, in ns

		// Calibration: the median of twelve event spacings against the period.
		const auto calibrate = [](uint64_t periodNanos, int forced, const std::vector<uint64_t>& spacings, unsigned* decidedOn, unsigned current = 1)
		{
			wasapi::BridgeCalibrator calibrator(periodNanos, current, forced);
			*decidedOn = 0;
			for (size_t i = 0; i < spacings.size(); i++)
				if (calibrator.addSpacing(spacings[i]))
					*decidedOn = static_cast<unsigned>(i + 1);
			return calibrator;
		};
		unsigned decidedOn = 0;
		std::vector<uint64_t> spacings(wasapi::bridgeCalibrationEvents - 1, period);
		wasapi::BridgeCalibrator partial = calibrate(period, 0, spacings, &decidedOn);
		harness.expectFalse(partial.decided(), "eleven events do not decide the bridge");
		spacings.push_back(period);
		wasapi::BridgeCalibrator steady = calibrate(period, 0, spacings, &decidedOn);
		harness.expectTrue(steady.decided(), "the twelfth event decides");
		harness.expectEqual(decidedOn, wasapi::bridgeCalibrationEvents, "on the twelfth spacing, once");
		harness.expectEqual(steady.factor(), 1u, "steady spacing at the period keeps a bridge of 1");
		harness.expectFalse(steady.forced(), "a calibrated bridge is not forced");
		harness.expectFalse(steady.addSpacing(period * 10), "spacings after the decision are ignored");
		harness.expectEqual(steady.factor(), 1u, "and do not change it");

		const uint64_t threshold = period + period / 2;
		wasapi::BridgeCalibrator atThreshold = calibrate(period, 0, std::vector<uint64_t>(12, threshold), &decidedOn);
		harness.expectEqual(atThreshold.factor(), 1u, "a median of exactly 1.5 periods keeps 1");
		wasapi::BridgeCalibrator below = calibrate(period, 0, std::vector<uint64_t>(12, threshold - 1000), &decidedOn);
		harness.expectEqual(below.factor(), 1u, "a median just below 1.5 periods keeps 1");
		wasapi::BridgeCalibrator above = calibrate(period, 0, std::vector<uint64_t>(12, threshold + 1000), &decidedOn);
		harness.expectEqual(above.factor(), 2u, "a median just above 1.5 periods bridges 2, rounded up");
		// The virtual cable of docs/features/asio.md: 10 ms against a 5.8 ms period.
		wasapi::BridgeCalibrator cable = calibrate(5805000, 0, std::vector<uint64_t>(12, 10000000), &decidedOn);
		harness.expectEqual(cable.factor(), 2u, "a 10 ms cycle over a 5.8 ms period bridges 2");

		std::vector<uint64_t> outliers(12, period);
		outliers[3] = period * 5;
		outliers[9] = period * 7;
		wasapi::BridgeCalibrator stalls = calibrate(period, 0, outliers, &decidedOn);
		harness.expectEqual(stalls.factor(), 1u, "two slow outliers among twelve do not move the median");

		wasapi::BridgeCalibrator capped = calibrate(period, 0, std::vector<uint64_t>(12, period * 20), &decidedOn);
		harness.expectEqual(capped.factor(), wasapi::bridgeCap, "a cycle of twenty periods is capped at 8");
		wasapi::BridgeCalibrator unknownPeriod = calibrate(0, 0, std::vector<uint64_t>(12, period * 3), &decidedOn);
		harness.expectEqual(unknownPeriod.factor(), 1u, "no period, no bridge");

		wasapi::BridgeCalibrator forced = calibrate(period, 3, std::vector<uint64_t>(12, period), &decidedOn);
		harness.expectTrue(forced.forced() && forced.decided(), "a forced value decides up front");
		harness.expectEqual(forced.factor(), 3u, "and wins over steady spacing");
		harness.expectEqual(decidedOn, 0u, "no spacing decides after it");
		for (int ignored : {1, 0, -2, 9})
		{
			wasapi::BridgeCalibrator notForced(period, 1, ignored);
			harness.expectFalse(notForced.forced() || notForced.decided(), "a forced value of " + std::to_string(ignored) + " is ignored");
		}
		wasapi::BridgeCalibrator forcedCap(period, 1, 8);
		harness.expectEqual(forcedCap.factor(), 8u, "the cap itself may be forced");

		// A stream that opened with a bridge (a buffer below the device
		// minimum) is judged against its device period, and never asked
		// to go below it.
		wasapi::BridgeCalibrator opened(period, 2, 0);
		harness.expectEqual(opened.factor(), 2u, "before any spacing the factor is the bridge the stream opened with");
		wasapi::BridgeCalibrator honoured = calibrate(period, 0, std::vector<uint64_t>(12, period * 2), &decidedOn, 2);
		harness.expectEqual(honoured.factor(), 2u, "events at the two-buffer device period keep the bridge of 2");
		wasapi::BridgeCalibrator underThree = calibrate(period, 0, std::vector<uint64_t>(12, period * 3), &decidedOn, 2);
		harness.expectEqual(underThree.factor(), 2u, "a median of 1.5 device periods keeps it");
		wasapi::BridgeCalibrator slowCable = calibrate(1333333, 0, std::vector<uint64_t>(12, 10000000), &decidedOn, 2);
		harness.expectEqual(slowCable.factor(), 8u, "64 frames over a 10 ms cycle: from 2 up to 8");
		wasapi::BridgeCalibrator fastEvents = calibrate(period, 0, std::vector<uint64_t>(12, period), &decidedOn, 4);
		harness.expectEqual(fastEvents.factor(), 4u, "events faster than the device period never lower the bridge");
		// The CI runner's cable (a 441-frame cycle at 44.1 kHz) under a
		// 64-frame stream: opened with four buffers per period, its 10 ms
		// cycle asks for seven; at 448 frames it signalled every 20 ms, and
		// the stream thread judges the reopened period again.
		const uint64_t runnerPeriod = 1451247;     // 64 frames at 44.1 kHz, in ns
		wasapi::BridgeCalibrator runnerOpened = calibrate(runnerPeriod, 0, std::vector<uint64_t>(12, 10000000), &decidedOn, 4);
		harness.expectEqual(runnerOpened.factor(), 7u, "a 10 ms cycle over 64 frames opened at 4 asks for 7");
		wasapi::BridgeCalibrator runnerReopened = calibrate(runnerPeriod, 0, std::vector<uint64_t>(12, 20000000), &decidedOn, 7);
		harness.expectEqual(runnerReopened.factor(), 8u, "the reopened 448-frame period signalled every 20 ms goes to the cap");
		wasapi::BridgeCalibrator runnerSettled = calibrate(runnerPeriod, 0, std::vector<uint64_t>(12, 11610000), &decidedOn, 8);
		harness.expectEqual(runnerSettled.factor(), 8u, "at 512 frames the cable keeps pace and the bridge stays");
		wasapi::BridgeCalibrator runnerCapped = calibrate(runnerPeriod, 0, std::vector<uint64_t>(12, 20000000), &decidedOn, 8);
		harness.expectEqual(runnerCapped.factor(), 8u, "at the cap a slower cycle asks for nothing more");
		wasapi::BridgeCalibrator forcedBelow(period, 4, 3);
		harness.expectFalse(forcedBelow.forced(), "a forced value at or below the opened bridge is ignored");
		harness.expectEqual(forcedBelow.factor(), 4u, "and the opened bridge stands");
		wasapi::BridgeCalibrator forcedAbove(period, 2, 5);
		harness.expectTrue(forcedAbove.forced(), "a forced value above the opened bridge decides");
		harness.expectEqual(forcedAbove.factor(), 5u, "with its own value");

		// Capture queue: two channels of 16 bit, room for two periods of 4 frames.
		const unsigned channels = 2, bytes = 2, frames = 4;
		wasapi::CaptureQueue queue;
		queue.reset(channels, bytes, frames * 2);
		harness.expectEqual(queue.capacityFrames(), static_cast<size_t>(8), "capacity is counted in frames");
		std::vector<uint16_t> left(frames), right(frames);
		void* planes[2] = {left.data(), right.data()};
		const auto packet = [](uint16_t first, size_t count)
		{
			std::vector<uint16_t> interleaved(count * 2);
			for (size_t f = 0; f < count; f++)
			{
				interleaved[f * 2] = static_cast<uint16_t>(first + f);
				interleaved[f * 2 + 1] = static_cast<uint16_t>(0x100 + first + f);
			}
			return interleaved;
		};

		std::vector<uint16_t> three = packet(1, 3);
		queue.push(three.data(), 3, false);
		for (unsigned f = 0; f < frames; f++)
			left[f] = right[f] = 0xffff;
		harness.expectFalse(queue.take(planes, frames), "a partial packet is not yet a period");
		harness.expectTrue(left == std::vector<uint16_t>(frames, 0) && right == std::vector<uint16_t>(frames, 0), "the short period is zero-filled");
		harness.expectEqual(queue.underruns(), static_cast<uint64_t>(1), "and counted as an underrun");
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(3), "the partial packet stays queued");
		std::vector<uint16_t> two = packet(4, 2);
		queue.push(two.data(), 2, false);
		harness.expectTrue(queue.take(planes, frames), "the next packet completes the period");
		harness.expectTrue(left == std::vector<uint16_t>({1, 2, 3, 4}) && right == std::vector<uint16_t>({0x101, 0x102, 0x103, 0x104}),
			"the period is deinterleaved across the two packets in order");
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(1), "the frame past the period waits for the next one");
		harness.expectEqual(queue.underruns(), static_cast<uint64_t>(1), "a full period is no underrun");

		std::vector<uint16_t> garbage = packet(0x55, 3);
		queue.push(garbage.data(), 3, true);
		harness.expectTrue(queue.take(planes, frames), "a silent packet still counts its frames");
		harness.expectTrue(left == std::vector<uint16_t>({5, 0, 0, 0}) && right == std::vector<uint16_t>({0x105, 0, 0, 0}),
			"and queues zeros in place of its data");
		queue.push(nullptr, 4, true);
		harness.expectTrue(queue.take(planes, frames), "a silent packet needs no data");
		harness.expectTrue(left == std::vector<uint16_t>(frames, 0), "and is silence");

		std::vector<uint16_t> flood = packet(10, 10);
		queue.push(flood.data(), 10, false);
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(8), "an oversized packet fills the queue to its capacity");
		queue.clear();
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(0), "clear empties the queue");

		// Output staging: bridge 4 over 128-frame periods.
		wasapi::OutputStager stager;
		stager.reset(4, 128);
		unsigned writes = 0;
		bool slotsInOrder = true, writesOnFourth = true, writeSize = true;
		for (unsigned n = 0; n < 10; n++)
		{
			const wasapi::OutputStager::Step step = stager.stage();
			slotsInOrder = slotsInOrder && step.slot == n % 4;
			const bool due = step.writeFrames != 0;
			writesOnFourth = writesOnFourth && due == (n % 4 == 3);
			if (due)
			{
				writes++;
				writeSize = writeSize && step.writeFrames == 512;
			}
		}
		harness.expectTrue(slotsInOrder, "each period lands at the next slot of the device block");
		harness.expectTrue(writesOnFourth, "the device is written every fourth period");
		harness.expectTrue(writeSize, "with four periods' frames");
		harness.expectEqual(writes, 2u, "ten periods at bridge 4 make two writes");
		harness.expectEqual(stager.staged(), 2u, "and leave two periods staged");
		stager.reset(1, 128);
		const wasapi::OutputStager::Step single = stager.stage();
		harness.expectTrue(single.slot == 0 && single.writeFrames == 128, "bridge 1 writes every period");

		// Health: a vanished device from either device call, or four silent waits.
		wasapi::StreamHealthJudge judge;
		harness.expectTrue(judge.judgeWait(false, S_OK) == wasapi::StreamHealth::Continue, "an event with good calls continues");
		harness.expectTrue(judge.judgeWait(false, AUDCLNT_E_BUFFER_TOO_LARGE) == wasapi::StreamHealth::Retry, "a failed period counts like a timeout");
		judge.judgeWait(true, S_OK);
		judge.judgeWait(false, E_FAIL);
		harness.expectTrue(judge.judgeWait(true, S_OK) == wasapi::StreamHealth::DeviceLost, "timeouts and failed periods add up");
		harness.expectTrue(judge.judgeWait(false, AUDCLNT_E_DEVICE_INVALIDATED) == wasapi::StreamHealth::DeviceLost, "an invalidated device from GetBuffer or ReleaseBuffer is lost");
		wasapi::StreamHealthJudge waits;
		for (unsigned i = 1; i < wasapi::deviceLostTimeouts; i++)
			harness.expectTrue(waits.judgeWait(true, S_OK) == wasapi::StreamHealth::Retry, "timeout " + std::to_string(i) + " is retried");
		harness.expectTrue(waits.judgeWait(true, S_OK) == wasapi::StreamHealth::DeviceLost, "the fourth timeout in a row is a lost device");
		wasapi::StreamHealthJudge recovering;
		for (unsigned i = 1; i < wasapi::deviceLostTimeouts; i++)
			recovering.judgeWait(true, S_OK);
		harness.expectEqual(recovering.consecutiveTimeouts(), 3u, "three timeouts are counted");
		harness.expectTrue(recovering.judgeWait(false, S_OK) == wasapi::StreamHealth::Continue, "an event between them continues");
		harness.expectEqual(recovering.consecutiveTimeouts(), 0u, "and resets the count");
		harness.expectTrue(recovering.judgeWait(true, S_OK) == wasapi::StreamHealth::Retry, "so the next timeout is the first again");
	}

	TEST_CASE(AsioTests, testWasapiCapturePacketTimeline)
	{
		namespace wasapi = eapo::asio::wasapi;

		wasapi::CapturePacketTimeline contiguous;
		contiguous.add(100, 32, 0);
		contiguous.add(132, 16, 0);
		harness.expectEqual(contiguous.counts().missingFrames, 0ull, "contiguous capture packets have no missing frames");
		harness.expectEqual(contiguous.counts().repeatedFrames, 0ull, "contiguous capture packets have no repeated frames");

		wasapi::CapturePacketTimeline gap;
		gap.add(100, 20, 0);
		gap.add(130, 10, 0);
		harness.expectEqual(gap.counts().missingFrames, 10ull, "a device-position gap counts the missing capture frames");

		wasapi::CapturePacketTimeline overlap;
		overlap.add(100, 20, 0);
		overlap.add(112, 16, 0);
		harness.expectEqual(overlap.counts().repeatedFrames, 8ull, "an overlapping packet counts the repeated capture frames");

		wasapi::CapturePacketTimeline discontinuity;
		discontinuity.add(100, 20, 0);
		discontinuity.add(120, 20, AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY);
		harness.expectEqual(discontinuity.counts().discontinuities, 1ull, "the WASAPI discontinuity flag is counted");
		harness.expectEqual(discontinuity.counts().missingFrames, 0ull, "a contiguous discontinuity does not invent missing frames");
		harness.expectEqual(discontinuity.counts().repeatedFrames, 0ull, "a discontinuity does not invent repeated frames");
	}

	eapo::asio::wasapi::EndpointSetup fakeRenderSetup(std::unique_ptr<asiotest::FakeEndpointClient> client,
		unsigned minPeriodFrames)
	{
		eapo::asio::wasapi::EndpointSetup setup;
		client->minimumPeriod = eapo::asio::wasapi::hnsFromFrames(minPeriodFrames, 48000);
		setup.client = std::move(client);
		setup.friendlyName = L"Deterministic endpoint";
		setup.channels = 2;
		setup.channelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
		setup.sampleRate = 48000;
		setup.container = {ASIOSTFloat32LSB, 32, 32, true};
		return setup;
	}

	TEST_CASE(AsioTests, testUnavailableDevicePeriod)
	{
		auto endpoint = std::make_unique<asiotest::FakeEndpointClient>(5);
		endpoint->periodResult = E_FAIL;
		eapo::asio::WasapiExclusiveTarget target({}, fakeRenderSetup(std::move(endpoint), 256));
		harness.expectEqual(target.init(nullptr), ASIOFalse, "a failed recording period query refuses initialization");
		char message[eapo::asio::errorMessageBytes] = {};
		target.getErrorMessage(message);
		harness.expect(std::strstr(message, "recording") && std::strstr(message, "period") && std::strstr(message, "0x80004005"),
			"the failure names the recording endpoint, query and HRESULT");
	}

	struct EndpointSampleHost
	{
		ASIOBufferInfo info = {};
		SampleCodec codec;
		std::atomic<unsigned> switches{0};
		double captured = 0.0;

		static EndpointSampleHost* current;
		static void bufferSwitch(long index, ASIOBool)
		{
			auto& host = *current;
			if (host.info.isInput)
			{
				double sample = 0.0;
				host.codec.toDouble(host.info.buffers[index], &sample, 1);
				if (sample != 0.0)
					host.captured = sample;
			}
			else
			{
				// Largest positive 24-bit PCM sample, normalized to [-1, 1).
				const double sample = 0.99999988079071044921875;
				for (unsigned i = 0; i < 256; i++)
					host.codec.fromDouble(&sample, static_cast<BYTE*>(host.info.buffers[index]) + 4 * i, 1);
			}
			host.switches.fetch_add(1, std::memory_order_release);
		}
		static long message(long, long, void*, double*) {return 0;}
	};
	EndpointSampleHost* EndpointSampleHost::current = nullptr;

	TEST_CASE(AsioTests, testWasapiTwentyFourBitSamplesKeepFullScaleAtTheEndpoint)
	{
		namespace wasapi = eapo::asio::wasapi;
		const BYTE fullScale[] = {0x00, 0xff, 0xff, 0x7f};
		for (bool capture : {false, true})
		{
			auto endpoint = std::make_unique<asiotest::FakeEndpointClient>(5);
			auto* observed = endpoint.get();
			if (capture)
				endpoint->setCaptureSample(fullScale);
			auto setup = fakeRenderSetup(std::move(endpoint), 256);
			setup.channels = 1;
			setup.channelMask = SPEAKER_FRONT_CENTER;
			const auto format = wasapi::makeFormat({ASIOSTInt32LSB24, 32, 24, false}, 1, 48000, SPEAKER_FRONT_CENTER);
			setup.container = wasapi::containerCandidates(&format.Format, sizeof(format)).front();
			eapo::asio::WasapiExclusiveTarget target(capture ? wasapi::EndpointSetup{} : std::move(setup),
				capture ? std::move(setup) : wasapi::EndpointSetup{});
			harness.requireEqual(target.init(nullptr), ASIOTrue, "the 24-in-32 endpoint initializes");
			ASIOChannelInfo channel = {};
			channel.isInput = capture ? ASIOTrue : ASIOFalse;
			harness.requireEqual(target.getChannelInfo(&channel), ASE_OK, "the endpoint announces its sample type");
			EndpointSampleHost host;
			host.info.isInput = channel.isInput;
			harness.require(eapo::asio::findSampleCodec(channel.type, host.codec), "the announced sample type has a codec");
			EndpointSampleHost::current = &host;
			ASIOCallbacks callbacks = {};
			callbacks.bufferSwitch = &EndpointSampleHost::bufferSwitch;
			callbacks.asioMessage = &EndpointSampleHost::message;
			harness.requireEqual(target.createBuffers(&host.info, 1, 256, &callbacks), ASE_OK, "the 24-in-32 stream opens");
			harness.requireEqual(target.start(), ASE_OK, "the 24-in-32 stream starts");
			const bool switched = waitUntil([&host] {return host.switches.load(std::memory_order_acquire) >= 4;}, 5000);
			target.stop();
			harness.expect(switched, "the endpoint completes four buffer switches");
			harness.expectEqual(observed->validBits(), 24u, "the opened device format retains 24 valid bits");
			if (capture)
				harness.expectEqual(host.captured, 0.99999988079071044921875, "left-justified capture reaches the application at full scale");
			else
			{
				harness.require(observed->buffer().size() >= 4, "the endpoint received a render buffer");
				harness.expect(std::memcmp(observed->buffer().data(), fullScale, 4) == 0,
					"full-scale 24-in-32 playback reaches the endpoint as 00 FF FF 7F");
			}
			target.disposeBuffers();
			EndpointSampleHost::current = nullptr;
		}
	}

	// #575: REW applies a UMIK's calibration when the input channel's name
	// carries the microphone's model, so a channel is named after its device.
	TEST_CASE(AsioTests, testWasapiChannelsAreNamedAfterTheirDevice)
	{
		namespace wasapi = eapo::asio::wasapi;
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.deviceName = L"TOPPING USB DAC";
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		capture.deviceName = L"UMIK-2";
		capture.channels = 1;
		capture.channelMask = SPEAKER_FRONT_CENTER;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the playback and recording endpoints initialize");

		ASIOChannelInfo input = {};
		input.isInput = ASIOTrue;
		input.channel = 0;
		harness.requireEqual(target.getChannelInfo(&input), ASE_OK, "the input channel is described");
		harness.expectEqual(std::string(input.name), std::string("UMIK-2 In 1"), "the input carries the microphone's name");

		ASIOChannelInfo output = {};
		output.isInput = ASIOFalse;
		output.channel = 1;
		harness.requireEqual(target.getChannelInfo(&output), ASE_OK, "the output channel is described");
		harness.expectEqual(std::string(output.name), std::string("TOPPING USB DAC Out 2"), "the output carries the DAC's name");
	}

	// #575: REW (JAsioHost passes the ANSI bytes to Java as UTF-8) listed an
	// entry over an endpoint named in Cyrillic as garbage and could not load
	// it, and Adobe Audition marked it "Not working". What the application
	// sees is printable ASCII; the engine's name for the stream, which
	// Device: lines match, is the target's getDriverName as before.
	TEST_CASE(AsioTests, testWasapiNamesForTheApplicationAreAscii)
	{
		const bool icu = eapo::asio::drivername::detail::Icu::instance().open != nullptr;
		const std::wstring friendly = L"\u0414\u0438\u043d\u0430\u043c\u0438\u043a (Eitr 2)";
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.friendlyName = friendly;
		render.deviceName = L"Eitr 2";
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		capture.deviceName = L"\u041c\u0438\u043a\u0440\u043e\u0444\u043e\u043d";
		capture.channels = 1;
		capture.channelMask = SPEAKER_FRONT_CENTER;
		auto* target = new eapo::asio::WasapiExclusiveTarget(std::move(render), std::move(capture));
		auto* wrapper = new AsioWrapper(target, testWrapperClsid, L"{A6974EEF-CBB1-4E81-B9CA-34B91FFF5279}",
			StreamOptions(), std::make_unique<PassthroughProcessor>(), target);
		harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "the endpoints initialize");

		char name[32] = {};
		wrapper->getDriverName(name);
		harness.expectEqual(std::string(name), std::string(icu ? "Dinamik (Eitr 2) (EQ APO XT)" : "(Eitr 2) (EQ APO XT)"),
			"the application sees the endpoint's name transliterated");

		ASIOChannelInfo input = {};
		input.isInput = ASIOTrue;
		input.channel = 0;
		harness.requireEqual(wrapper->getChannelInfo(&input), ASE_OK, "the input channel is described");
		harness.expectEqual(std::string(input.name), std::string(icu ? "Mikrofon In 1" : "In 1"),
			"the input carries the microphone's name in ASCII");

		char engineName[32] = {};
		target->getDriverName(engineName);
		char expected[64] = {};
		WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, friendly.c_str(), -1, expected, sizeof(expected), "?", nullptr);
		harness.expectEqual(std::string(engineName), std::string(expected),
			"the target's own name stays the ANSI form the engine is given");
		target->Release();
		wrapper->Release();
	}

	// #575: a DAC and a measurement microphone are two devices on two
	// clocks. The drift follower keeps the input on the playback clock, and
	// the input latency the host sees is the cushion it keeps: one device
	// period, one packet and half a packet until it has settled.
	TEST_CASE(AsioTests, testWasapiTwoDevicesRunTheFollowerAndReportItsCushion)
	{
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.containerId = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		capture.containerId = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(2, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the two devices initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");
		long input = 0;
		long output = 0;
		harness.requireEqual(target.getLatencies(&input, &output), ASE_OK, "the latencies are reported");
		harness.expectEqual(input, 696L, "the input latency is the follower's cushion, 256 + 256 + (96 + 24 + 64)");
		harness.requireEqual(target.start(), ASE_OK, "the two-device stream starts");
		const bool switched = waitUntil([&host] {return host.switches() >= 8;}, 5000);
		target.stop();
		harness.expect(switched, "the two-device stream completes eight buffer switches");
		harness.expect(target.counters().follower, "two devices run the drift follower");
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testBufferedInputReportsDriverQueueAndResamplerDelay)
	{
		auto dac = std::make_unique<asiotest::FakeEndpointClient>(6);
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(6);
		dac->setExactClock();
		microphone->setCapturePackets(true);
		microphone->shareTicksWith(dac.get());
		auto render = fakeRenderSetup(std::move(dac), 256);
		microphone->setLatency(10000); // 1 ms at 48 kHz
		auto capture = fakeRenderSetup(std::move(microphone), 256);
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture), true);
		asiotest::HostStub::Options options;
		options.sampleType = ASIOSTFloat32LSB;
		asiotest::HostStub host(options);
		host.openChannels(2, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the two endpoints initialize");
		harness.requireEqual(host.createBuffers(&target, 128), ASE_OK, "the buffered stream opens");
		long input = 0;
		harness.requireEqual(target.getLatencies(&input, nullptr), ASE_OK, "the target reports the input latency");
		harness.expectEqual(input, 696L + 2400L + 32L + 48L, "the input includes the cushion, reserve, group delay and driver share");
		harness.requireEqual(target.start(), ASE_OK, "the buffered stream starts");
		const bool ran = waitUntil([&host] {return host.switches() >= 64;}, 20000);
		target.stop();
		harness.require(ran, "the buffered stream delivers switches");
		double peak = 0.0;
		for (size_t channel = 0; channel < 2; channel++)
		{
			const auto& recorded = host.inputRecord(channel);
			unsigned checked = 0;
			for (size_t f = 0; f < recorded.size() / sizeof(float); f += 128)
			{
				float sample = 0.0f;
				std::memcpy(&sample, &recorded[f * sizeof(float)], sizeof(float));
				if (sample == 0.0f && checked == 0)
					continue;
				// The first output is queued behind the silent 256-frame prime.
				// Both ASIO slots are measured at their nominal switch positions.
				const double age = static_cast<double>(f) - sample;
				peak = (std::max)(peak, std::abs(age - (input - 48)));
				checked++;
			}
			harness.expect(checked > 0, "both channels carry the timestamped ramp");
		}
		std::printf("buffer switch ramp: lead 256 frames, peak age error %.6f frames\n", peak);
		harness.expect(peak < 128, "the ramp age is within one ASIO slot of the reported latency");
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testClockPreparationAndResetBeforeTheFirstEvent)
	{
		auto dac = std::make_unique<asiotest::FakeEndpointClient>(10000);
		const auto* observed = dac.get();
		auto render = fakeRenderSetup(std::move(dac), 256);
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(10000), 256);
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture), true);
		asiotest::HostStub host({});
		host.openChannels(1, 1);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the endpoints initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "the stream opens");
		for (unsigned run = 1; run <= 2; run++)
		{
			harness.requireEqual(target.start(), ASE_OK, "the stream primes before the first event");
			target.stop();
			harness.expectEqual(observed->clockQueries(), 0u, "no event queried the clock");
			harness.expect(observed->preparedAtStart(), "the clock was acquired before start");
			harness.expectEqual(observed->resets(), run, "stopping immediately resets the primed origin");
		}
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testUntimedStreamWithdrawsTheFilterLatency)
	{
		auto dac = std::make_unique<asiotest::FakeEndpointClient>(5);
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
		microphone->setCapturePackets(true);
		microphone->setUntimed();
		microphone->shareTicksWith(dac.get());
		eapo::asio::WasapiExclusiveTarget target(fakeRenderSetup(std::move(dac), 256), fakeRenderSetup(std::move(microphone), 256), true);
		asiotest::HostStub host({});
		host.openChannels(1, 1);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the endpoints initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "the untimed stream opens");
		harness.requireEqual(target.start(), ASE_OK, "the untimed stream starts");
		const bool ran = waitUntil([&host] {return host.switches() >= 420;}, 20000);
		target.stop();
		harness.require(ran, "the stream passes the clock timeout");
		long input = 0;
		target.getLatencies(&input, nullptr);
		harness.expectEqual(input, static_cast<long>(target.counters().followerTargetFrames), "the queue-only stream reports no filter delay");
		harness.expect(host.latencyChanges() != 0, "the host is notified when the filter goes away");
		harness.requireEqual(target.start(), ASE_OK, "a new stream retries the clocks");
		target.getLatencies(&input, nullptr);
		target.stop();
		harness.expectEqual(input, static_cast<long>(target.counters().followerTargetFrames) + 32L, "a restart provisionally reports the filter again");
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testBufferedRunSharesOnlyArrivalLearningWithPlainDriver)
	{
		uint64_t plainTarget = 0;
		for (unsigned run = 0; run < 3; run++)
		{
			auto dac = std::make_unique<asiotest::FakeEndpointClient>(6);
			auto microphone = std::make_unique<asiotest::FakeEndpointClient>(6);
			dac->setExactClock();
			microphone->setCaptureBurst(3);
			microphone->shareTicksWith(dac.get());
			auto render = fakeRenderSetup(std::move(dac), 256);
			auto capture = fakeRenderSetup(std::move(microphone), 256);
			capture.learningId = L"#658 cache test microphone";
			eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture), run != 1);
			asiotest::HostStub host({});
			host.openChannels(1, 1);
			harness.requireEqual(target.init(nullptr), ASIOTrue, "the endpoints initialize");
			harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "the stream opens");
			if (run == 0)
			{
				harness.requireEqual(target.start(), ASE_OK, "the first object measures the burst");
				const bool ran = waitUntil([&host] {return host.switches() >= 48;}, 20000);
				target.stop();
				harness.require(ran, "the buffered run delivered switches");
			}
			else if (run == 1)
			{
				harness.expect(target.counters().followerArrivalFrames >= 3 * 256, "the plain driver recalls at least one full burst");
				plainTarget = target.counters().followerTargetFrames;
			}
			else
			{
				const auto buffered = target.counters().followerTargetFrames;
				harness.expect(buffered > plainTarget && buffered < plainTarget + 2400, "the reserve does not double-count the plain driver's burst margin");
			}
			host.disposeBuffers();
		}
	}

	// #658: a reserve raises the level reported to the application, but
	// only when the two endpoints run on different clocks.
	TEST_CASE(AsioTests, testWasapiInputReserveOnlyChangesTwoDevices)
	{
		const GUID dacContainer = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		const GUID micContainer = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		const BYTE half[] = {0x00, 0x00, 0x00, 0x3f};
		for (const bool twoDevices : {false, true})
		{
			long plainInput = 0, plainOutput = 0;
			uint64_t plainCapacity = 0;
			for (const bool enabled : {false, true})
			{
				auto dac = std::make_unique<asiotest::FakeEndpointClient>(5);
				auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
				// A burst too large for the target makes the follower aim at
				// its limit, so the test can check what still fits above it.
				microphone->setCaptureBurst(twoDevices ? 32 : 1);
				microphone->setCaptureSample(half);
				microphone->shareTicksWith(dac.get());
				auto render = fakeRenderSetup(std::move(dac), 256);
				render.containerId = dacContainer;
				render.deviceName = L"TOPPING USB DAC";
				auto capture = fakeRenderSetup(std::move(microphone), 256);
				capture.containerId = twoDevices ? micContainer : dacContainer;
				capture.deviceName = twoDevices ? L"UMIK-2" : L"TOPPING USB DAC";
				StreamOptions options;
				options.inputReserve = enabled;
				options.processInput = false;
				eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture), options.inputReserve);
				AsioWrapper wrapper(&target, testWrapperClsid, testTargetClsid, options, std::make_unique<PassthroughProcessor>(), &target);
				asiotest::HostStub::Options hostOptions;
				hostOptions.sampleType = ASIOSTFloat32LSB;
				hostOptions.outputSeed = 0;
				asiotest::HostStub host(hostOptions);
				host.openChannels(2, 2);
				harness.requireEqual(wrapper.init(nullptr), ASIOTrue, "the wrapped endpoints initialize");
				harness.requireEqual(host.createBuffers(&wrapper, 256), ASE_OK, "the wrapped stream opens at 256 frames");
				long input = 0, output = 0;
				harness.requireEqual(wrapper.getLatencies(&input, &output), ASE_OK, "the wrapper reports both latencies");
				const auto opened = target.counters();
				harness.expectEqual(opened.follower, twoDevices, "only two devices use the follower");
				if (!enabled)
				{
					plainInput = input;
					plainOutput = output;
					plainCapacity = opened.captureQueueFrames;
					host.disposeBuffers();
					continue;
				}
				const long reserve = twoDevices ? 2400L : 0L; // 50 ms at 48 kHz
				const long filterDelay = twoDevices ? static_cast<long>(eapo::asio::wasapi::DriftResampler::delayFrames) : 0;
				harness.expectEqual(input, plainInput + reserve + filterDelay, "only two devices add the reserve and conversion delay to the input latency");
				harness.expectEqual(output, plainOutput, "the output latency never changes");
				harness.expectEqual(opened.captureQueueFrames, plainCapacity + 2 * static_cast<uint64_t>(reserve),
					"only two devices grow the capture queue by twice the reserve");
				harness.requireEqual(wrapper.start(), ASE_OK, "the stream with the option starts");
				if (twoDevices)
				{
					// Wait for the burst to raise the target beyond even the
					// largest bridge, rather than count callbacks on a timer.
					const bool ran = waitUntil([&target, input] {
						long level = 0;
						return target.getLatencies(&level, nullptr) == ASE_OK
							&& level > input + 256L * static_cast<long>(eapo::asio::wasapi::bridgeCap);
					}, 20000);
					wrapper.stop();
					harness.require(ran, "the stream runs past the first burst");
					const auto stopped = target.counters();
					harness.require(stopped.followerArrivalFrames >= 32 * 256, "the follower saw the burst");
					harness.expectEqual(stopped.followerTargetFrames + static_cast<uint64_t>(reserve) + 256 * stopped.bridge,
						stopped.captureQueueFrames, "the highest target leaves a reserve and a playback period free");
				}
				else
				{
					const bool switched = waitUntil([&host] {return host.switches() >= 1;}, 20000);
					wrapper.stop();
					const auto& recorded = host.inputRecord(0);
					harness.require(switched && recorded.size() >= sizeof(half), "the shared-clock stream delivered input");
					harness.expect(std::memcmp(recorded.data(), half, sizeof(half)) == 0, "one device delivers the first sample without pre-roll");
				}
				host.disposeBuffers();
			}
		}
	}

	// #658: a recording stream in exclusive mode holds one period. Read
	// only at the playback events, a microphone that delivers every 10 ms
	// under a 20 ms playback period lost every other packet; a measurement
	// program saw a clock hundreds of ppm off, or a sweep with holes. The
	// recorder's own event empties it now. A stream thread that stalls for
	// a recording period on a busy machine still loses that packet, so the
	// bound is a quarter of what was recorded, where half used to go.
	TEST_CASE(AsioTests, testWasapiTwoDevicesReadTheRecorderAtItsOwnEvents)
	{
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(20), 960);
		render.containerId = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		auto recorder = std::make_unique<asiotest::FakeEndpointClient>(10);
		recorder->setCapturePackets(true);
		recorder->setCaptureHoldsOnePacket(true);
		const asiotest::FakeEndpointClient* recorderFake = recorder.get();
		auto capture = fakeRenderSetup(std::move(recorder), 480);
		capture.containerId = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(2, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the two devices initialize");
		harness.requireEqual(host.createBuffers(&target, 1024), ASE_OK, "their stream buffers open at 1024 frames");
		harness.requireEqual(target.start(), ASE_OK, "the two-device stream starts");
		const bool switched = waitUntil([&host] {return host.switches() >= 50;}, 10000);
		target.stop();
		harness.require(switched, "the stream completes fifty buffer switches");
		const eapo::asio::WasapiExclusiveTarget::Counters counters = target.counters();
		// Fifty 20 ms periods are about a hundred 480-frame packets. Read at
		// the playback events alone, about fifty arrive and as many are lost.
		const uint64_t taken = recorderFake->packetsTaken();
		harness.expect(taken >= 70, "at least seventy packets reached the stream; taken " + std::to_string(taken));
		harness.expect(counters.captureMissingFrames <= taken * 480 / 3,
			"at most a quarter of what was recorded is lost; lost " + std::to_string(counters.captureMissingFrames) + " frames beside " + std::to_string(taken) + " packets");
		host.disposeBuffers();
	}

	// One device's playback and recording endpoints share a clock: no
	// follower, and the input latency stays the captured device period. One
	// device is one container and one adapter name.
	TEST_CASE(AsioTests, testWasapiOneDeviceKeepsTheSharedClockPath)
	{
		const GUID device = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.containerId = device;
		render.deviceName = L"TOPPING USB DAC";
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		capture.containerId = device;
		capture.deviceName = L"TOPPING USB DAC";
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(2, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the device's two endpoints initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");
		long input = 0;
		long output = 0;
		harness.requireEqual(target.getLatencies(&input, &output), ASE_OK, "the latencies are reported");
		harness.expectEqual(input, 256L, "the input latency is one device period, 1 x 256");
		harness.requireEqual(target.start(), ASE_OK, "the one-device stream starts");
		const bool switched = waitUntil([&host] {return host.switches() >= 8;}, 5000);
		target.stop();
		harness.expect(switched, "the one-device stream completes eight buffer switches");
		harness.expectFalse(target.counters().follower, "one device keeps the shared-clock path");
		host.disposeBuffers();
	}

	// #575 inside a running target: a DAC and a microphone on two fakes
	// that tick at the same nominal cadence. The microphone's packets come
	// by elapsed time with their QPC times, the follower pre-rolls, settles
	// and hands the microphone to the host. Real threads: only what cannot
	// flake is asserted, no drop or repeat counts.
	TEST_CASE(AsioTests, testWasapiTwoDevicesDeliverTheMicrophoneThroughTheFollower)
	{
		// 0.5f, the sample the microphone records.
		const BYTE half[] = {0x00, 0x00, 0x00, 0x3f};
		auto dac = std::make_unique<asiotest::FakeEndpointClient>(5);
		const asiotest::FakeEndpointClient* playbackClock = dac.get();
		auto render = fakeRenderSetup(std::move(dac), 256);
		render.containerId = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		render.deviceName = L"TOPPING USB DAC";
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
		microphone->setCaptureSample(half);
		microphone->setCapturePackets(true);
		// One tick source, so a delayed timer thread cannot make up a drift.
		microphone->shareTicksWith(playbackClock);
		auto capture = fakeRenderSetup(std::move(microphone), 256);
		capture.containerId = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		capture.deviceName = L"UMIK-2";
		capture.channels = 1;
		capture.channelMask = SPEAKER_FRONT_CENTER;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(1, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the DAC and the microphone initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");
		harness.requireEqual(target.start(), ASE_OK, "the two-device stream starts");
		// About three seconds at 5 ms per switch: pre-roll, a second of
		// settling and more. The deadline only bounds a slow machine.
		const bool ran = waitUntil([&host] {return host.switches() >= 560;}, 20000);
		target.stop();
		harness.expect(ran, "the stream completes 560 buffer switches");
		const eapo::asio::WasapiExclusiveTarget::Counters counters = target.counters();
		harness.expect(counters.follower, "the two devices run the drift follower");
		harness.expect(counters.followerHeldFrames < counters.periods * 256, "the recording left pre-roll");
		const std::vector<unsigned char>& recorded = host.inputRecord(0);
		bool arrived = false;
		for (size_t i = 0; i + 4 <= recorded.size() && !arrived; i += 4)
			arrived = std::memcmp(&recorded[i], half, 4) == 0;
		harness.expect(arrived, "the microphone's sample reached the host");
		host.disposeBuffers();
	}

	// A microphone that delivers nothing keeps the follower in its pre-roll:
	// the input is silent without an underrun, so the held frames are what
	// shows it.
	TEST_CASE(AsioTests, testWasapiSilentMicrophoneShowsAsHeldFrames)
	{
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.containerId = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		render.deviceName = L"TOPPING USB DAC";
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		capture.containerId = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		capture.deviceName = L"UMIK-2";
		capture.channels = 1;
		capture.channelMask = SPEAKER_FRONT_CENTER;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(1, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the DAC and the silent microphone initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");

		harness.requireEqual(target.start(), ASE_OK, "the stream starts");
		const bool firstRan = waitUntil([&host] {return host.switches() >= 300;}, 20000);
		target.stop();
		harness.require(firstRan, "the stream completes 300 buffer switches");
		const eapo::asio::WasapiExclusiveTarget::Counters first = target.counters();
		harness.expect(first.follower, "the two devices run the drift follower");
		harness.expectFalse(first.followerSettled, "a microphone that delivers nothing never lets the follower settle");
		harness.expectEqual(first.followerHeldFrames, first.periods * 256,
			"every period was held silence, 256 frames each");

		const unsigned long switchesBefore = host.switches();
		harness.requireEqual(target.start(), ASE_OK, "the stream starts again");
		const bool secondRan = waitUntil([&host, switchesBefore] {return host.switches() >= switchesBefore + 100;}, 20000);
		target.stop();
		harness.require(secondRan, "the second run completes 100 buffer switches");
		const eapo::asio::WasapiExclusiveTarget::Counters second = target.counters();
		harness.expect(second.followerHeldFrames >= first.followerHeldFrames + 100 * 256,
			"the held frames keep growing while the microphone stays silent");
		harness.expectFalse(second.followerSettled, "the follower still has not settled");
		host.disposeBuffers();
	}

	bool recordCarries(const std::vector<unsigned char>& record, size_t from, size_t to, const BYTE (&sample)[4]);

	// #575: VB-Audio Cable A accepts a 256-frame period and delivers at its
	// own cycle anyway. With two devices nothing needs the recording period
	// to match the playback one, so the microphone opens at its own default
	// period and the follower's cushion allows for it; one device keeps
	// opening both at the playback period.
	void microphonePeriod(bool twoDevices)
	{
		const GUID dacContainer = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		const GUID micContainer = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.containerId = dacContainer;
		render.deviceName = L"TOPPING USB DAC";
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
		asiotest::FakeEndpointClient* observed = microphone.get();
		auto capture = fakeRenderSetup(std::move(microphone), 256);
		observed->defaultPeriod = eapo::asio::wasapi::hnsFromFrames(480, 48000);
		capture.containerId = twoDevices ? micContainer : dacContainer;
		capture.deviceName = twoDevices ? L"UMIK-2" : L"TOPPING USB DAC";
		capture.channels = 1;
		capture.channelMask = SPEAKER_FRONT_CENTER;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(1, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the playback and recording endpoints initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");
		long input = 0;
		long output = 0;
		harness.requireEqual(target.getLatencies(&input, &output), ASE_OK, "the latencies are reported");
		if (twoDevices)
		{
			harness.expectEqual(observed->expectedFrames(), 480u, "the microphone of another device opens at its own default period");
			harness.expectEqual(input, 976L, "the input latency allows for its packets, 256 + 480 + 240");
		}
		else
		{
			harness.expectEqual(observed->expectedFrames(), 256u, "one device's recording endpoint opens at the playback period");
			harness.expectEqual(input, 256L, "one device's input latency stays one device period");
		}
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testWasapiTwoDevicesOpenTheMicrophoneAtItsOwnPeriod)
	{
		microphonePeriod(true);
	}

	TEST_CASE(AsioTests, testWasapiOneDeviceOpensTheMicrophoneAtThePlaybackPeriod)
	{
		microphonePeriod(false);
	}

	// #575: VB-Audio Cable A hands over three 256-frame packets every 16 ms,
	// all stamped with the moment they arrived. The follower must take the
	// burst for one arrival. DriftFollowerTests times the corrections: a
	// delayed stream thread here can miss playback events while capture
	// keeps counting ticks.
	TEST_CASE(AsioTests, testWasapiTwoDevicesFollowAMicrophoneThatDeliversInBursts)
	{
		const BYTE half[] = {0x00, 0x00, 0x00, 0x3f};
		auto cable = std::make_unique<asiotest::FakeEndpointClient>(5);
		const asiotest::FakeEndpointClient* playbackClock = cable.get();
		auto render = fakeRenderSetup(std::move(cable), 256);
		render.containerId = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		render.deviceName = L"VB-Audio Virtual Cable";
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
		microphone->setCaptureSample(half);
		microphone->setCaptureBurst(3);
		// One tick source: a machine that delays one fake's timer thread
		// must not make up a drift for the follower to correct.
		microphone->shareTicksWith(playbackClock);
		auto capture = fakeRenderSetup(std::move(microphone), 256);
		capture.containerId = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		capture.deviceName = L"VB-Audio Cable A";
		capture.channels = 1;
		capture.channelMask = SPEAKER_FRONT_CENTER;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(1, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the cable's playback and the bursty recording endpoint initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");
		harness.requireEqual(target.start(), ASE_OK, "the stream starts");
		const bool ran = waitUntil([&host] {return host.switches() >= 600;}, 30000);
		target.stop();
		harness.require(ran, "the stream completes 600 buffer switches");
		const eapo::asio::WasapiExclusiveTarget::Counters counters = target.counters();
		harness.expect(counters.follower, "the two devices run the drift follower");
		harness.expect(counters.followerArrivalFrames >= 3 * 256, "one arrival covers at least the three packets");
		harness.expect(recordCarries(host.inputRecord(0), 0, host.inputRecord(0).size(), half), "the microphone's sample reached the host");
		host.disposeBuffers();
	}

	// Whether a 4-byte sample occurs in an input record between two byte offsets.
	bool recordCarries(const std::vector<unsigned char>& record, size_t from, size_t to, const BYTE (&sample)[4])
	{
		for (size_t i = from; i + 4 <= to && i + 4 <= record.size(); i += 4)
			if (std::memcmp(&record[i], sample, 4) == 0)
				return true;
		return false;
	}

	// A host that stops and starts again without disposeBuffers must not
	// hear what the microphone recorded before the stop. The microphone
	// records 0.5 in the first run and -0.5 in the second, so any 0.5 after
	// the restart is the first run's tail.
	void restartWithoutDisposeBeginsClean(bool twoDevices)
	{
		const BYTE before[] = {0x00, 0x00, 0x00, 0x3f};
		const BYTE after[] = {0x00, 0x00, 0x00, 0xbf};
		const GUID dacContainer = {0x6d241b5e, 0xcf73, 0x4043, {0xa8, 0x5f, 0xef, 0x11, 0xd4, 0x67, 0x09, 0x55}};
		const GUID micContainer = {0x466a3acf, 0x0324, 0x46f9, {0x9a, 0x38, 0xfb, 0x08, 0xff, 0xdd, 0x20, 0x8e}};
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.containerId = dacContainer;
		render.deviceName = L"TOPPING USB DAC";
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
		asiotest::FakeEndpointClient* observed = microphone.get();
		microphone->setCaptureSample(before);
		microphone->setCapturePackets(true);
		auto capture = fakeRenderSetup(std::move(microphone), 256);
		capture.containerId = twoDevices ? micContainer : dacContainer;
		capture.deviceName = twoDevices ? L"UMIK-2" : L"TOPPING USB DAC";
		capture.channels = 1;
		capture.channelMask = SPEAKER_FRONT_CENTER;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(1, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the playback and recording endpoints initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");

		harness.requireEqual(target.start(), ASE_OK, "the first run starts");
		const bool firstRan = waitUntil([&host] {return host.switches() >= 300;}, 20000);
		target.stop();
		harness.require(firstRan, "the first run completes 300 buffer switches");
		const size_t restartAt = host.inputRecord(0).size();
		harness.require(recordCarries(host.inputRecord(0), 0, restartAt, before), "the first run hands the host the microphone");
		harness.expectEqual(target.counters().follower, twoDevices, twoDevices ? "two devices run the follower" : "one device keeps the shared clock");

		observed->setCaptureSample(after);
		const unsigned long switchesBefore = host.switches();
		harness.requireEqual(target.start(), ASE_OK, "the second run starts without disposeBuffers");
		const bool secondRan = waitUntil([&host, switchesBefore] {return host.switches() >= switchesBefore + 100;}, 20000);
		target.stop();
		harness.require(secondRan, "the second run completes 100 buffer switches");
		const std::vector<unsigned char>& record = host.inputRecord(0);
		harness.expectFalse(recordCarries(record, restartAt, record.size(), before),
			"nothing the microphone recorded before the stop reaches the host after the restart");
		harness.expect(recordCarries(record, restartAt, record.size(), after), "the second run hands the host the microphone");
		if (twoDevices)
		{
			const BYTE silence[4] = {};
			harness.require(record.size() >= restartAt + 4, "the second run recorded input");
			harness.expect(std::memcmp(&record[restartAt], silence, 4) == 0, "the second run begins with pre-roll silence");
		}
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testWasapiTwoDevicesRestartWithoutTheFirstRunsTail)
	{
		restartWithoutDisposeBeginsClean(true);
	}

	TEST_CASE(AsioTests, testWasapiOneDeviceRestartsWithoutTheFirstRunsTail)
	{
		restartWithoutDisposeBeginsClean(false);
	}

	// Every built-in or virtual device carries the computer's container
	// {00000000-0000-0000-FFFF-FFFFFFFFFFFF}: an onboard codec and a virtual
	// cable share it and still run on two clocks.
	TEST_CASE(AsioTests, testWasapiTwoDevicesInTheComputerContainerRunTheFollower)
	{
		const GUID computer = {0x00000000, 0x0000, 0x0000, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}};
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		render.containerId = computer;
		render.deviceName = L"Realtek(R) Audio";
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		capture.containerId = computer;
		capture.deviceName = L"VB-Audio Virtual Cable";
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(2, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the onboard output and the cable's input initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open at 256 frames");
		long input = 0;
		long output = 0;
		harness.requireEqual(target.getLatencies(&input, &output), ASE_OK, "the latencies are reported");
		harness.expectEqual(input, 696L, "the input latency is the follower's cushion, 256 + 256 + (96 + 24 + 64)");
		harness.requireEqual(target.start(), ASE_OK, "the stream starts");
		const bool switched = waitUntil([&host] {return host.switches() >= 8;}, 5000);
		target.stop();
		harness.expect(switched, "the stream completes eight buffer switches");
		harness.expect(target.counters().follower, "two adapters in the computer's container run the drift follower");
		host.disposeBuffers();
	}

	// #575: a DAC set to 96 kHz and a microphone that only does 48 kHz are
	// one ASIO device at the first rate both accept.
	TEST_CASE(AsioTests, testWasapiTwoDevicesOpenAtARateBothAccept)
	{
		auto dac = std::make_unique<asiotest::FakeEndpointClient>(5);
		dac->setSupportedRates({96000, 48000});
		auto render = fakeRenderSetup(std::move(dac), 256);
		render.sampleRate = 96000;
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
		microphone->setSupportedRates({48000});
		auto capture = fakeRenderSetup(std::move(microphone), 256);
		capture.sampleRate = 48000;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		harness.requireEqual(target.init(nullptr), ASIOTrue, "a 96 kHz DAC and a 48 kHz microphone initialize together");
		ASIOSampleRate rate = 0.0;
		harness.requireEqual(target.getSampleRate(&rate), ASE_OK, "the pair reports its rate");
		harness.expectEqual(rate, 48000.0, "the pair runs at 48 kHz, the rate both accept");
	}

	TEST_CASE(AsioTests, testWasapiTwoDevicesWithoutACommonRateFailWithAReason)
	{
		auto dac = std::make_unique<asiotest::FakeEndpointClient>(5);
		dac->setSupportedRates({96000});
		auto render = fakeRenderSetup(std::move(dac), 256);
		render.sampleRate = 96000;
		auto microphone = std::make_unique<asiotest::FakeEndpointClient>(5);
		microphone->setSupportedRates({44100});
		auto capture = fakeRenderSetup(std::move(microphone), 256);
		capture.sampleRate = 44100;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		harness.expectEqual(target.init(nullptr), ASIOFalse, "a 96 kHz-only DAC and a 44.1 kHz-only microphone do not open");
		char message[eapo::asio::errorMessageBytes] = {};
		target.getErrorMessage(message);
		harness.expect(std::strstr(message, "share no exclusive-mode sample rate") != nullptr,
			std::string("the failure says the two share no rate: ") + message);
	}

	TEST_CASE(AsioTests, testWasapiChannelNameShortensTheDeviceButKeepsTheChannel)
	{
		auto capture = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		capture.deviceName = L"Measurement Microphone With A Long Name";
		capture.channels = 12;
		capture.channelMask = 0;
		eapo::asio::WasapiExclusiveTarget target(eapo::asio::wasapi::EndpointSetup{}, std::move(capture));
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the recording endpoint initializes");
		ASIOChannelInfo info = {};
		info.isInput = ASIOTrue;
		info.channel = 11;
		harness.requireEqual(target.getChannelInfo(&info), ASE_OK, "the twelfth input is described");
		// 31 bytes and the terminator: 25 of the device name, a space, "In 12".
		harness.expectEqual(std::string(info.name), std::string("Measurement Microphone Wi In 12"),
			"the device part is cut, the direction and the number are not");
	}

	TEST_CASE(AsioTests, testWasapiChannelWithoutADeviceNameKeepsTheNumberedName)
	{
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		eapo::asio::WasapiExclusiveTarget target(std::move(render), eapo::asio::wasapi::EndpointSetup{});
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the playback endpoint initializes");
		ASIOChannelInfo info = {};
		info.isInput = ASIOFalse;
		info.channel = 0;
		harness.requireEqual(target.getChannelInfo(&info), ASE_OK, "the output is described");
		harness.expectEqual(std::string(info.name), std::string("Out 1"), "an endpoint without a device name keeps the numbered name");
	}

	TEST_CASE(AsioTests, testWasapiReportsNoClockForQueriesAndSelectionsOutsideTheRateRange)
	{
		auto render = fakeRenderSetup(std::make_unique<asiotest::FakeEndpointClient>(5), 256);
		eapo::asio::WasapiExclusiveTarget target(std::move(render), {});
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the playback endpoint initializes");
		for (double rate : {0.0, -1.0, 1000001.0})
		{
			harness.expectEqual(target.canSampleRate(rate), ASE_NoClock, "cannot offer " + std::to_string(rate));
			harness.expectEqual(target.setSampleRate(rate), ASE_NoClock, "cannot select " + std::to_string(rate));
		}
	}

	TEST_CASE(AsioTests, testWasapiEndpointClientCalibration)
	{
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;

		{
			auto endpoint = std::make_unique<asiotest::FakeEndpointClient>(5);
			asiotest::FakeEndpointClient* observed = endpoint.get();
			eapo::asio::WasapiExclusiveTarget target(fakeRenderSetup(std::move(endpoint), 256), {});
			asiotest::HostStub host(hostOptions);
			host.openChannels(0, 2);
			harness.requireEqual(target.init(nullptr), ASIOTrue, "the cadence-controlled endpoint initializes");
			harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "its stream buffers open");
			harness.requireEqual(target.start(), ASE_OK, "its stream starts");
			const bool enoughEvents = waitUntil([&host] {return host.switches() >= 12;}, 5000);
			target.stop();
			const eapo::asio::WasapiExclusiveTarget::Counters counters = target.counters();
			harness.expect(enoughEvents, "the stream thread reaches the calibration event count before the deadline");
			harness.expectEqual(observed->initializeCalls(), 1u, "events at the requested cadence do not reopen the endpoint");
			harness.expectEqual(counters.bridge, 1ull, "calibration keeps a one-period bridge");
			harness.expect(counters.periods >= 12, "the stream thread observed enough events to calibrate");
			host.disposeBuffers();
		}

		{
			auto endpoint = std::make_unique<asiotest::FakeEndpointClient>(10);
			asiotest::FakeEndpointClient* observed = endpoint.get();
			eapo::asio::WasapiExclusiveTarget target(fakeRenderSetup(std::move(endpoint), 64), {});
			asiotest::HostStub host(hostOptions);
			host.openChannels(0, 2);
			harness.requireEqual(target.init(nullptr), ASIOTrue, "the slow endpoint initializes");
			harness.requireEqual(host.createBuffers(&target, 64), ASE_OK, "the slow endpoint opens at 64 frames");
			harness.requireEqual(target.start(), ASE_OK, "the slow endpoint starts");
			const bool recalibrated = waitUntil([observed, &host] {
				return observed->initializeCalls() >= 2 && host.latencyChanges() >= 1;
			}, 5000);
			target.stop();
			const eapo::asio::WasapiExclusiveTarget::Counters counters = target.counters();
			harness.expect(recalibrated, "the slow endpoint finishes recalibration before the deadline");
			harness.expect(observed->initializeCalls() >= 2, "calibration reopens a slow endpoint with a larger device period");
			harness.expect(counters.bridge > 1, "the reopened stream reports the calibrated bridge");
			harness.expect(host.latencyChanges() >= 1, "the host is told that rebridge changed latency");
			host.disposeBuffers();
		}
	}

	// The position the first buffer switch of a run reports, read from the
	// ASIOTime the endpoint target hands the host.
	struct FirstSwitchPosition
	{
		std::atomic<unsigned> switches{0};
		std::atomic<uint64_t> position{UINT64_MAX};
	};
	FirstSwitchPosition firstSwitchPosition;

	void recordFirstSwitchPosition(asiotest::HostStub& host, long)
	{
		if (firstSwitchPosition.switches.fetch_add(1, std::memory_order_acq_rel) == 0)
		{
			const ASIOSamples& samples = host.lastTimeInfo().timeInfo.samplePosition;
			firstSwitchPosition.position.store((static_cast<uint64_t>(samples.hi) << 32) | samples.lo,
				std::memory_order_release);
		}
	}

	// asio.h has the sample position return to zero at start(). The endpoint
	// target used to reset it only in createBuffers, so a run after a stop
	// began where the previous one had ended.
	TEST_CASE(AsioTests, testWasapiEndpointRestartResetsSamplePosition)
	{
		auto endpoint = std::make_unique<asiotest::FakeEndpointClient>(5);
		eapo::asio::WasapiExclusiveTarget target(fakeRenderSetup(std::move(endpoint), 256), {});
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTFloat32LSB;
		hostOptions.outputSeed = 0;
		asiotest::HostStub host(hostOptions);
		host.openChannels(0, 2);
		host.onSwitch = &recordFirstSwitchPosition;
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the restart endpoint initializes");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "its stream buffers open");
		for (unsigned run = 0; run < 2; run++)
		{
			firstSwitchPosition.switches.store(0, std::memory_order_release);
			firstSwitchPosition.position.store(UINT64_MAX, std::memory_order_release);
			harness.requireEqual(target.start(), ASE_OK, "the stream starts");
			const bool switched = waitUntil([] {
				return firstSwitchPosition.switches.load(std::memory_order_acquire) >= 4;
			}, 5000);
			target.stop();
			harness.expect(switched, "the run reaches four buffer switches before the deadline");
			harness.expectEqual(firstSwitchPosition.position.load(std::memory_order_acquire), uint64_t(0),
				run == 0 ? "the first run starts at sample position 0" : "a run after a stop starts at sample position 0 again");
		}
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testLosingTheRecorderAtPacketSizeStopsBothDevicesAndRequestsOneReset)
	{
		auto player = std::make_unique<asiotest::FakeEndpointClient>(5);
		auto recorder = std::make_unique<asiotest::FakeEndpointClient>(5);
		auto* playback = player.get();
		auto* recording = recorder.get();
		recorder->setCapturePackets(true);
		auto render = fakeRenderSetup(std::move(player), 256);
		auto capture = fakeRenderSetup(std::move(recorder), 256);
		render.containerId.Data1 = 1;
		capture.containerId.Data1 = 2;
		eapo::asio::WasapiExclusiveTarget target(std::move(render), std::move(capture));
		asiotest::HostStub::Options options;
		options.sampleType = ASIOSTFloat32LSB;
		asiotest::HostStub host(options);
		host.openChannels(2, 2);
		harness.requireEqual(target.init(nullptr), ASIOTrue, "the two devices initialize");
		harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "their stream buffers open");
		harness.requireEqual(target.start(), ASE_OK, "the two-device stream starts");
		recording->invalidateRecorder();
		const bool stopped = waitUntil([&] {return playback->stopped() && recording->stopped();}, 20000);
		target.stop();
		harness.expect(stopped, "losing the recorder stops both devices before the host calls stop");
		harness.expectEqual(host.resetRequests(), 1ul, "recorder loss asks the ASIO host to reset once");
		char message[eapo::asio::errorMessageBytes] = {};
		target.getErrorMessage(message);
		harness.expectEqual(std::string(message), std::string("The device went away; it may have been unplugged"),
			"recorder loss reports the lost device");
		host.disposeBuffers();
	}

	TEST_CASE(AsioTests, testWasapiEndpointClientDeviceLost)
	{
		for (HRESULT failure : {AUDCLNT_E_DEVICE_INVALIDATED, AUDCLNT_E_RESOURCES_INVALIDATED, AUDCLNT_E_SERVICE_NOT_RUNNING, E_FAIL})
		{
			auto endpoint = std::make_unique<asiotest::FakeEndpointClient>(5);
			auto* observed = endpoint.get();
			std::vector<HRESULT> results{S_OK, E_FAIL, E_FAIL, E_FAIL, S_OK}; // silent prime, three misses, recovery
			results.insert(results.end(), failure == E_FAIL ? 4 : 1, failure);
			endpoint->setReleaseResults(results);
			eapo::asio::WasapiExclusiveTarget target(fakeRenderSetup(std::move(endpoint), 256), {});
			asiotest::HostStub::Options hostOptions;
			hostOptions.sampleType = ASIOSTFloat32LSB;
			asiotest::HostStub host(hostOptions);
			host.openChannels(0, 2);
			harness.requireEqual(target.init(nullptr), ASIOTrue, "the device-loss endpoint initializes");
			harness.requireEqual(host.createBuffers(&target, 256), ASE_OK, "its stream buffers open");
			FILE* log = nullptr;
			harness.require(tmpfile_s(&log) == 0 && log != nullptr, "device loss log opens");
			Logging::useStream(log, false, true, false);
			SCOPE_EXIT {Logging::useStream(stderr, false, false, false); std::fclose(log);};
			harness.requireEqual(target.start(), ASE_OK, "its stream starts");
			waitUntil([&] {return observed->stopped() || observed->releaseCalls() > results.size();}, 5000);
			target.stop();
			harness.expectEqual(observed->releaseCalls(), static_cast<unsigned>(results.size()), "device loss stops at the failing period");
			harness.expectEqual(host.resetRequests(), 1ul, "device loss asks the ASIO host to reset once");
			char message[eapo::asio::errorMessageBytes] = {};
			target.getErrorMessage(message);
			if (failure == AUDCLNT_E_DEVICE_INVALIDATED)
				harness.expect(std::strstr(message, "went away") != nullptr, "the failure names the lost device");
			std::rewind(log);
			wchar_t line[1024] = {};
			unsigned reports = 0;
			while (std::fgetws(line, 1024, log) != nullptr)
				if (*message && std::wstring(line).find(std::wstring(message, message + std::strlen(message))) != std::wstring::npos)
					reports++;
			harness.expectEqual(reports, 1u, "the stop reason reaches the log once");
			host.disposeBuffers();
		}
	}

	// Audit #348 TD-10: a Korean endpoint name, narrowed with the ANSI code
	// page by the WASAPI target, must widen back to the same text and never be
	// cut in the middle of a double-byte character. Pinned with code page 949
	// so the check does not depend on the runner's system locale.
	TEST_CASE(AsioTests, testDriverNameText)
	{
		if (!IsValidCodePage(949))
		{
			harness.skip("DriverNameText requires code page 949");
			return;
		}
		// "AB" + U+C2A4 U+D53C U+CEE4 in code page 949.
		const char korean[] = {'A', 'B', '\xBD', '\xBA', '\xC7', '\xC7', '\xC4', '\xBF', '\0'};
		wchar_t wide[16] = {};
		eapo::asio::drivername::widen(korean, wide, 16, 949);
		harness.expect(std::wstring(wide) == std::wstring(L"AB\uC2A4\uD53C\uCEE4"),
			"a code page 949 name widens to the same text");

		harness.expectEqual(eapo::asio::drivername::characterBoundary(korean, 8, 5, 949), static_cast<size_t>(4),
			"a cut at 5 bytes drops the lead byte of the second character");
		harness.expectEqual(eapo::asio::drivername::characterBoundary(korean, 8, 6, 949), static_cast<size_t>(6),
			"a cut on a boundary keeps it");
		const char utf8[] = {'A', '\xE2', '\x82', '\xAC', 'B', '\0'};
		harness.expectEqual(eapo::asio::drivername::characterBoundary(utf8, 5, 3, CP_UTF8), static_cast<size_t>(1),
			"a UTF-8 sequence is not split at the byte limit");
		harness.expectEqual(eapo::asio::drivername::characterBoundary(utf8, 5, 4, CP_UTF8), static_cast<size_t>(4),
			"a complete UTF-8 sequence is retained");
		harness.expectEqual(eapo::asio::drivername::characterBoundary(korean, 8, 31, 949), static_cast<size_t>(8),
			"a short name is kept whole");

		const char ascii[] = "TOPPING USB DAC";
		wchar_t asciiWide[8] = {};
		eapo::asio::drivername::widen(ascii, asciiWide, 8, 949);
		harness.expect(std::wstring(asciiWide) == std::wstring(L"TOPPING"),
			"widening truncates to the destination and terminates it");
	}

	// #575: the names an ASIO application sees are printable ASCII.
	TEST_CASE(AsioTests, testDriverNameAscii)
	{
		using namespace eapo::asio::drivername;
		harness.expectEqual(asciiName(L"TOPPING  USB DAC - Speakers "), std::string("TOPPING  USB DAC - Speakers "),
			"a printable ASCII name is kept exactly, spaces included");
		harness.expectEqual(keepPrintableAscii(L"\u3000Eitr\u00a02\t- \u2605 x\u00e9 "), std::string("Eitr 2 - x"),
			"other characters are dropped, spaces folded and the ends trimmed");
		const bool icu = detail::Icu::instance().open != nullptr;
		if (!icu)
			std::printf("DriverNameAscii: this Windows has no icu.dll; only the fallback is checked\n");
		harness.expectEqual(asciiName(L"\u0414\u0438\u043d\u0430\u043c\u0438\u043a"), std::string(icu ? "Dinamik" : ""),
			"a Cyrillic name is transliterated");
		harness.expectEqual(asciiName(L"Haut-parleurs (R\u00e9altek)"), std::string(icu ? "Haut-parleurs (Realtek)" : "Haut-parleurs (Raltek)"),
			"accents are removed");
		if (icu)
		{
			const std::string korean = asciiName(L"\uc2a4\ud53c\ucee4");
			harness.expect(!korean.empty() && isPrintableAscii(std::wstring(korean.begin(), korean.end())),
				std::string("a Korean name becomes Latin letters: ") + korean);
		}
		harness.expectEqual(asciiName(L"\u2605\u2606"), std::string(), "a name of symbols leaves nothing");

		char buffer[8] = {};
		copyAsciiName(L"Microphone", buffer, sizeof(buffer));
		harness.expectEqual(std::string(buffer), std::string("Microph"), "the fixed buffer is cut and terminated");
		copyAsciiName(L"Ab cd", buffer, 4);
		harness.expectEqual(std::string(buffer), std::string("Ab"), "a cut never ends on a space");
	}

	TEST_CASE(AsioTests, testCodecBytePatterns)
	{
		SampleCodec codec;
		eapo::asio::findSampleCodec(ASIOSTInt16LSB, codec);
		const unsigned char maxLsb[2] = {0xff, 0x7f};
		double value = 0.0;
		codec.toDouble(maxLsb, &value, 1);
		harness.expectNear(value, 32767.0 / 32768.0, 1e-7, "Int16LSB 0x7fff is just under full scale");

		eapo::asio::findSampleCodec(ASIOSTInt16MSB, codec);
		const unsigned char maxMsb[2] = {0x80, 0x00};
		codec.toDouble(maxMsb, &value, 1);
		harness.expectNear(value, -1.0, 1e-7, "Int16MSB 0x8000 is negative full scale");

		eapo::asio::findSampleCodec(ASIOSTInt24LSB, codec);
		const unsigned char minus24[3] = {0x00, 0x00, 0x80};
		codec.toDouble(minus24, &value, 1);
		harness.expectNear(value, -1.0, 1e-7, "Int24LSB sign-extends from bit 23");

		eapo::asio::findSampleCodec(ASIOSTInt32LSB24, codec);
		const unsigned char low24[4] = {0xff, 0xff, 0x7f, 0x00};
		codec.toDouble(low24, &value, 1);
		harness.expectNear(value, 8388607.0 / 8388608.0, 1e-7, "Int32LSB24 keeps its 24 valid bits right-aligned");
		const unsigned char neg24[4] = {0x00, 0x00, 0x80, 0x00};
		codec.toDouble(neg24, &value, 1);
		harness.expectNear(value, -1.0, 1e-7, "Int32LSB24 sign-extends from bit 23");
		unsigned char written[4] = {};
		const double minusOne = -1.0;
		codec.fromDouble(&minusOne, written, 1);
		harness.expectEqual(static_cast<int>(written[3]), 0, "Int32LSB24 writes nothing above its 24 bits");

		eapo::asio::findSampleCodec(ASIOSTFloat32MSB, codec);
		const double one = 1.0;
		codec.fromDouble(&one, written, 1);
		harness.expectEqual(static_cast<int>(written[0]), 0x3f, "Float32MSB writes big-endian");
		harness.expectEqual(static_cast<int>(written[1]), 0x80, "Float32MSB writes big-endian (second byte)");
	}

	// ---- trampolines ----

	class CountingSink final : public eapo::asio::ITargetCallbackSink
	{
	public:
		unsigned switches = 0, rateChanges = 0, messages = 0;
		long lastIndex = -1;

		void onBufferSwitch(long index, ASIOBool) noexcept override
		{
			switches++;
			lastIndex = index;
		}

		ASIOTime* onBufferSwitchTimeInfo(ASIOTime* params, long index, ASIOBool) noexcept override
		{
			switches++;
			lastIndex = index;
			return params;
		}

		void onSampleRateDidChange(ASIOSampleRate) noexcept override
		{
			rateChanges++;
		}

		long onAsioMessage(long, long, void*, double*) noexcept override
		{
			messages++;
			return 42;
		}
	};

	TEST_CASE(AsioTests, testTrampolines)
	{
		using eapo::asio::CallbackTrampolines::claim;
		using eapo::asio::CallbackTrampolines::release;
		CountingSink sinks[eapo::asio::CallbackTrampolines::slotCount + 1];
		ASIOCallbacks* sets[eapo::asio::CallbackTrampolines::slotCount] = {};
		for (unsigned i = 0; i < eapo::asio::CallbackTrampolines::slotCount; i++)
		{
			sets[i] = claim(&sinks[i]);
			harness.require(sets[i] != nullptr, "slot " + std::to_string(i) + " can be claimed");
		}
		harness.expect(claim(&sinks[eapo::asio::CallbackTrampolines::slotCount]) == nullptr, "a fifth claim finds no slot");
		for (unsigned i = 0; i < eapo::asio::CallbackTrampolines::slotCount; i++)
		{
			for (unsigned j = 0; j < eapo::asio::CallbackTrampolines::slotCount; j++)
				harness.expect(i == j || sets[i] != sets[j], "slots hand out distinct callback sets");
		}
		sets[1]->bufferSwitch(1, ASIOTrue);
		sets[1]->sampleRateDidChange(44100.0);
		harness.expectEqual(sets[1]->asioMessage(kAsioResetRequest, 0, nullptr, nullptr), 42L, "asioMessage reaches the bound sink");
		harness.expectEqual(sinks[1].switches, 1u, "bufferSwitch reaches the bound sink");
		harness.expectEqual(sinks[1].lastIndex, 1L, "the switch index is forwarded");
		harness.expectEqual(sinks[0].switches, 0u, "other sinks are untouched");
		harness.expect(release(&sinks[1]), "a released slot with no entrants is drained");
		sets[1]->bufferSwitch(0, ASIOTrue);
		harness.expectEqual(sinks[1].switches, 1u, "a released slot drops callbacks");
		harness.expectEqual(sets[1]->asioMessage(kAsioResetRequest, 0, nullptr, nullptr), 0L, "a released slot answers 0");
		harness.expect(claim(&sinks[4]) == sets[1], "the released-and-drained slot is reused");

		using eapo::asio::CallbackTrampolines::testEnter;
		using eapo::asio::CallbackTrampolines::testLeave;
		harness.require(testEnter(sets[1]), "a callback can enter before release");
		harness.expectFalse(release(&sinks[4]), "release reports an entrant that has not drained");
		sets[1]->bufferSwitch(0, ASIOTrue);
		harness.expectEqual(sinks[4].switches, 0u, "a callback after CLOSED is dropped");
		harness.expect(claim(&sinks[1]) == nullptr, "a released-but-undrained slot is not reused");
		testLeave(sets[1]);
		harness.expect(claim(&sinks[1]) == sets[1], "a retired slot is reusable after its entrant drains");
		for (CountingSink& sink : sinks)
			release(&sink);
	}

	ASIOCallbacks* failedCreateEnteredCallback = nullptr;
	bool failedCreateCallbackEntered = false;

	void enterFailedCreateCallback(ASIOCallbacks* callbacks, std::span<ASIOBufferInfo>)
	{
		failedCreateEnteredCallback = callbacks;
		failedCreateCallbackEntered = eapo::asio::CallbackTrampolines::testEnter(callbacks);
	}

	void pumpDuringStop(FakeAsioDriver* fake)
	{
		fake->pump(1);
	}

	void resetRequestDuringStop(FakeAsioDriver* fake)
	{
		fake->raiseResetRequest();
	}

	AsioWrapper* stopFromSwitchWrapper = nullptr;

	void stopFromFirstSwitch(asiotest::HostStub&, long)
	{
		AsioWrapper* wrapper = stopFromSwitchWrapper;
		stopFromSwitchWrapper = nullptr;
		if (wrapper != nullptr)
			wrapper->stop();
	}

	// ---- wrapper: state machine ----

	TEST_CASE(AsioTests, testDisposeLeavesFreedHostArrayAlone)
	{
		// JAsioHost, which REW uses, frees its ASIOBufferInfo array and its
		// callbacks before it calls ASIODisposeBuffers. The wrapper wrote two
		// null pointers into that array there, and REW crashed when a new
		// measurement reopened the driver (#658).
		FakeAsioConfig config;
		StreamOptions options;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		std::vector<ASIOBufferInfo> infos = outputInfos(2);
		ASIOCallbacks callbacks = *rig.host->callbacks();
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "the freed-array fixture initializes");
		harness.requireEqual(rig.wrapper->createBuffers(infos.data(), static_cast<long>(infos.size()), 64, &callbacks),
			ASE_OK, "the freed-array fixture opens buffers");
		harness.expect(infos[0].buffers[0] != nullptr && infos[1].buffers[1] != nullptr, "createBuffers hands the buffers back");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "the freed-array fixture starts");
		harness.requireEqual(rig.control()->pump(2), S_OK, "the freed-array fixture streams");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "the freed-array fixture stops");
		std::memset(infos.data(), 0xA5, infos.size() * sizeof(ASIOBufferInfo));
		std::memset(&callbacks, 0xA5, sizeof(callbacks));
		const std::vector<unsigned char> sentinel(infos.size() * sizeof(ASIOBufferInfo), 0xA5);
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose succeeds after the host freed its array");
		harness.expect(std::memcmp(infos.data(), sentinel.data(), sentinel.size()) == 0,
			"dispose never writes into the host's freed array");
		std::vector<ASIOBufferInfo> again = outputInfos(2);
		harness.expectEqual(rig.wrapper->createBuffers(again.data(), static_cast<long>(again.size()), 64, rig.host->callbacks()),
			ASE_OK, "the driver reopens for the next measurement");
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "the reopened buffers dispose");
	}

	TEST_CASE(AsioTests, testPeriodDuringStopDoesNotEnterApplication)
	{
		// A driver may serve one more period while the application is inside
		// ASIOStop. foobar2000's ASIO host never got stop back when that
		// period entered its bufferSwitch, and the device repeated its last
		// buffer as a loud hum (#658). That period now plays silence.
		FakeAsioConfig config;
		config.inputChannels = 0;
		config.outputChannels = 1;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.host->openChannels(0, 1);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "the stop-period fixture initializes");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_OK, "the stop-period fixture opens buffers");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "the stop-period fixture starts");
		harness.requireEqual(rig.control()->pump(3), S_OK, "the stop-period fixture streams");
		const unsigned long before = rig.host->switches();
		harness.requireEqual(rig.control()->clearRecords(), S_OK, "the records before stop are cleared");
		rig.fake->setStopHookForTesting(&pumpDuringStop);
		harness.expectEqual(rig.wrapper->stop(), ASE_OK, "stop succeeds with a period inside it");
		rig.fake->setStopHookForTesting(nullptr);
		harness.expectEqual(rig.counters().periods, 4ul, "the driver served one period during stop");
		harness.expectEqual(rig.host->switches(), before, "that period did not enter the application");
		const std::vector<unsigned char> output = captured(rig.control(), 0);
		harness.require(!output.empty(), "the period during stop reached the device");
		harness.expect(std::all_of(output.begin(), output.end(), [](unsigned char b) {return b == 0;}),
			"the period during stop played silence");
		harness.expectEqual(rig.wrapper->start(), ASE_OK, "the stream starts again");
		harness.requireEqual(rig.control()->pump(1), S_OK, "the restarted stream streams");
		harness.expectEqual(rig.host->switches(), before + 1, "a restarted stream calls the application again");

		// A message the driver sends while the application is inside
		// ASIOStop does not reach the application either; once stopped it does.
		const unsigned long resets = rig.host->resetRequests();
		rig.fake->setStopHookForTesting(&resetRequestDuringStop);
		harness.expectEqual(rig.wrapper->stop(), ASE_OK, "stop succeeds with a message inside it");
		rig.fake->setStopHookForTesting(nullptr);
		harness.expectEqual(rig.host->resetRequests(), resets, "a reset request during stop did not reach the application");
		harness.requireEqual(rig.control()->raiseResetRequest(), S_OK, "the driver asks for a reset after stop");
		harness.expectEqual(rig.host->resetRequests(), resets + 1, "a reset request after stop reaches the application");
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "the stop-period fixture disposes");
	}

	TEST_CASE(AsioTests, testStopInsideDirectCallbackPlaysSilence)
	{
		// An application that stops from inside its bufferSwitch, or whose
		// stop begins on another thread meanwhile: the half of that period
		// plays silence, with or without outputReady, not what it held from
		// two periods before (#658).
		for (const bool callOutputReady : {false, true})
		{
			const std::string label = callOutputReady ? "with outputReady" : "without outputReady";
			FakeAsioConfig config;
			config.inputChannels = 0;
			config.outputChannels = 1;
			StreamOptions options;
			options.processInput = false;
			asiotest::HostStub::Options hostOptions;
			hostOptions.callOutputReady = callOutputReady;
			ScriptedRig rig(manualRig, config, options, hostOptions);
			rig.host->openChannels(0, 1);
			harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, label + ": the direct stop fixture initializes");
			harness.requireEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_OK, label + ": the direct stop fixture opens buffers");
			harness.requireEqual(rig.wrapper->start(), ASE_OK, label + ": the direct stop fixture starts");
			harness.requireEqual(rig.control()->pump(4), S_OK, label + ": the direct stop fixture streams");
			const std::vector<unsigned char> playing = captured(rig.control(), 0);
			harness.require(std::any_of(playing.begin(), playing.end(), [](unsigned char b) {return b != 0;}),
				label + ": the periods before the stop carry sound");
			harness.requireEqual(rig.control()->clearRecords(), S_OK, label + ": the records before stop are cleared");
			const unsigned long before = rig.host->switches();
			stopFromSwitchWrapper = rig.wrapper;
			rig.host->onSwitch = &stopFromFirstSwitch;
			harness.requireEqual(rig.control()->pump(1), S_OK, label + ": a period runs into the stop");
			rig.host->onSwitch = nullptr;
			harness.expect(rig.wrapper->state() == AsioWrapper::State::Prepared, label + ": the application's stop took effect");
			harness.expectEqual(rig.host->switches(), before + 1, label + ": the period called the application once");
			const std::vector<unsigned char> output = captured(rig.control(), 0);
			harness.require(!output.empty(), label + ": the period of the stop reached the device");
			harness.expect(std::all_of(output.begin(), output.end(), [](unsigned char b) {return b == 0;}),
				label + ": the period of the stop played silence");
			harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, label + ": the direct stop fixture disposes");
		}
	}

	TEST_CASE(AsioTests, testStopInsideResampledPeriodEndsItsCalls)
	{
		// With resampling one device period can need several application
		// buffers. When the application calls stop from the first, the
		// period does not call it again (#658).
		FakeAsioConfig config;
		config.inputChannels = 0;
		config.outputChannels = 1;
		config.minSize = 256;
		config.preferredSize = 256;
		StreamOptions options;
		options.processInput = false;
		options.allowResampling = true;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.host->openChannels(0, 1);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "the resampled stop fixture initializes");
		harness.requireEqual(rig.wrapper->setSampleRate(44100.0), ASE_OK, "the application picks a converted rate");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_OK, "the resampled stop fixture opens buffers");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "the resampled stop fixture starts");
		harness.requireEqual(rig.control()->pump(4), S_OK, "the resampled stop fixture streams");
		const unsigned long before = rig.host->switches();
		harness.require(before >= 8, "a device period took several application buffers");
		stopFromSwitchWrapper = rig.wrapper;
		rig.host->onSwitch = &stopFromFirstSwitch;
		harness.requireEqual(rig.control()->pump(1), S_OK, "a period runs into the stop");
		rig.host->onSwitch = nullptr;
		harness.expect(rig.wrapper->state() == AsioWrapper::State::Prepared, "the application's stop took effect");
		harness.expectEqual(rig.host->switches(), before + 1, "the period called the application once, not again after its stop");
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "the resampled stop fixture disposes");
	}

	TEST_CASE(AsioTests, testStateMachineOrdering)
	{
		FakeAsioConfig config;
		StreamOptions options;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(2, 2);

		harness.expectEqual(w->start(), ASE_InvalidMode, "start before init is refused");
		harness.expectEqual(rig.host->createBuffers(w, 64), ASE_InvalidMode, "createBuffers before init is refused");
		harness.expectEqual(w->init(nullptr), ASIOTrue, "init succeeds");
		harness.expectEqual(w->init(nullptr), ASIOTrue, "a second init is a yes");
		harness.expectEqual(rig.counters().initCalls, 1ul, "the target is initialized once");
		harness.expect(w->state() == AsioWrapper::State::Initialized, "state is Initialized after init");
		harness.expectEqual(w->start(), ASE_InvalidMode, "start before createBuffers is refused");
		harness.expectEqual(w->stop(), ASE_InvalidMode, "stop before start is refused");
		harness.expectEqual(w->disposeBuffers(), ASE_InvalidMode, "disposeBuffers without buffers is refused");
		harness.expectEqual(rig.counters().startCalls, 0ul, "refused calls never reach the target");

		harness.expectEqual(rig.host->createBuffers(w, 64), ASE_OK, "createBuffers succeeds");
		harness.expect(w->state() == AsioWrapper::State::Prepared, "state is Prepared");
		harness.expectEqual(rig.processor->opens, 1u, "the processor was opened once");
		harness.expectEqual(rig.processor->openedWith.frames, 64u, "the processor saw the buffer size");
		harness.expectEqual(rig.processor->openedWith.channels[0], 2u, "the processor saw every output channel");
		harness.expectEqual(rig.processor->openedWith.channels[1], 2u, "the processor saw every input channel");
		harness.expectNear(rig.processor->openedWith.sampleRate, 48000.0, 0.0, "the processor saw the rate");
		harness.expectEqual(rig.processor->openedWith.outputPcmBits, 32u, "the processor saw the target output PCM depth");
		harness.expect(std::wstring(rig.processor->openedWith.deviceName) == L"FakeAsio", "the processor saw the target name");
		harness.expect(std::wstring(rig.processor->openedWith.deviceGuid) == testTargetClsid, "the processor saw the target CLSID");
		harness.expectEqual(rig.host->createBuffers(w, 64), ASE_InvalidMode, "a second createBuffers is refused");

		harness.expectEqual(w->start(), ASE_OK, "start succeeds");
		harness.expect(w->state() == AsioWrapper::State::Running, "state is Running");
		harness.expectEqual(w->start(), ASE_InvalidMode, "a second start is refused");
		harness.expectEqual(w->stop(), ASE_OK, "stop succeeds");
		harness.expect(w->state() == AsioWrapper::State::Prepared, "state is Prepared after stop");
		harness.expectEqual(w->disposeBuffers(), ASE_OK, "disposeBuffers succeeds");
		harness.expect(w->state() == AsioWrapper::State::Initialized, "state is Initialized after dispose");
		harness.expectEqual(rig.processor->closes, 1u, "the processor was closed once");
		harness.expectEqual(rig.counters().disposeBuffersCalls, 1ul, "the target's buffers were disposed");

		harness.expectEqual(rig.host->createBuffers(w, 128), ASE_OK, "buffers can be created again");
		harness.expectEqual(rig.processor->openedWith.frames, 128u, "the second open sees the new size");
		harness.expectEqual(w->start(), ASE_OK, "start after re-create");
		harness.expectEqual(w->disposeBuffers(), ASE_OK, "disposeBuffers while running stops first");
		harness.expectEqual(rig.counters().stopCalls, 2ul, "the target was stopped by the implicit stop");

		char name[32] = {};
		w->getDriverName(name);
		harness.expect(std::string(name) == "FakeAsio (EQ APO XT)", std::string("the driver name carries the suffix: ") + name);
	}

	TEST_CASE(AsioTests, testQuarantinedCallbackDetachesHostArrayAndDefersTargetDispose)
	{
		FakeAsioConfig config;
		StreamOptions options;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		std::vector<ASIOBufferInfo> oldInfos = outputInfos(2);
		std::vector<ASIOBufferInfo> newInfos = outputInfos(2);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "the quarantine fixture initializes");
		harness.requireEqual(rig.wrapper->createBuffers(oldInfos.data(), static_cast<long>(oldInfos.size()), 64, rig.host->callbacks()),
			ASE_OK, "the quarantine fixture opens buffers");
		ASIOCallbacks* callbacks = rig.fake->callbackSetForTesting();
		harness.require(eapo::asio::CallbackTrampolines::testEnter(callbacks), "a target callback is held in flight");
		const MMRESULT timer = timeBeginPeriod(1);
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose returns after the bounded quarantine wait");
		if (timer == TIMERR_NOERROR)
			timeEndPeriod(1);
		harness.expect(oldInfos[0].buffers[0] != nullptr && oldInfos[0].buffers[1] != nullptr,
			"dispose never writes into the host's array, which the host may have freed already (#658)");
		harness.expectEqual(rig.counters().disposeBuffersCalls, 0ul, "the target buffers remain alive while its callback is in flight");
		harness.expectEqual(rig.processor->closes, 0u, "the processor remains open while its callback is in flight");
		std::memset(oldInfos.data(), 0xA5, oldInfos.size() * sizeof(ASIOBufferInfo));
		const std::vector<unsigned char> sentinel(oldInfos.size() * sizeof(ASIOBufferInfo), 0xA5);
		harness.expectEqual(rig.wrapper->createBuffers(newInfos.data(), static_cast<long>(newInfos.size()), 64, rig.host->callbacks()),
			ASE_InvalidMode, "createBuffers refuses to overwrite the host callback snapshot while the old callback is quarantined");
		eapo::asio::CallbackTrampolines::testLeave(callbacks);
		harness.expectEqual(rig.wrapper->createBuffers(newInfos.data(), static_cast<long>(newInfos.size()), 64, rig.host->callbacks()),
			ASE_OK, "the drained quarantine permits a fresh callback snapshot");
		harness.expectEqual(rig.counters().disposeBuffersCalls, 1ul, "the old target buffers are disposed only after the callback drains");
		harness.expectEqual(rig.processor->closes, 1u, "the old processor closes only after the callback drains");
		harness.expect(std::memcmp(oldInfos.data(), sentinel.data(), sentinel.size()) == 0,
			"releasing the quarantine never writes through the expired host array");
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "the reopened stream disposes normally");
	}

	TEST_CASE(AsioTests, testFailedProcessorOpenQuarantineDetachesHostArray)
	{
		FakeAsioConfig config;
		StreamOptions options;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		std::vector<ASIOBufferInfo> oldInfos = outputInfos(2);
		std::vector<ASIOBufferInfo> newInfos = outputInfos(2);
		rig.processor->openStatus = OpenReport::Status::Unavailable;
		rig.processor->enterCallbackFrom = rig.fake;
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "the failed-open quarantine fixture initializes");
		const MMRESULT timer = timeBeginPeriod(1);
		harness.expectEqual(rig.wrapper->createBuffers(oldInfos.data(), static_cast<long>(oldInfos.size()), 64, rig.host->callbacks()),
			ASE_HWMalfunction, "a processor failure returns after the bounded quarantine wait");
		if (timer == TIMERR_NOERROR)
			timeEndPeriod(1);
		harness.require(rig.processor->callbackEntered, "the processor failure left a target callback in flight");
		harness.expect(oldInfos[0].buffers[0] == nullptr && oldInfos[0].buffers[1] == nullptr,
			"the failed create returns the old host buffer pointers before the array can expire");
		harness.expectEqual(rig.counters().disposeBuffersCalls, 0ul, "failed-create target buffers remain alive while the callback is in flight");
		harness.expectEqual(rig.processor->closes, 0u, "a partially opened processor remains alive while the callback is in flight");
		std::memset(oldInfos.data(), 0xA5, oldInfos.size() * sizeof(ASIOBufferInfo));
		const std::vector<unsigned char> sentinel(oldInfos.size() * sizeof(ASIOBufferInfo), 0xA5);
		harness.expectEqual(rig.wrapper->createBuffers(newInfos.data(), static_cast<long>(newInfos.size()), 64, rig.host->callbacks()),
			ASE_InvalidMode, "the failed create cannot replace callbacks before the old one drains");
		eapo::asio::CallbackTrampolines::testLeave(rig.processor->enteredCallback);
		rig.processor->enterCallbackFrom = nullptr;
		rig.processor->openStatus = OpenReport::Status::Ok;
		harness.expectEqual(rig.wrapper->createBuffers(newInfos.data(), static_cast<long>(newInfos.size()), 64, rig.host->callbacks()),
			ASE_OK, "the failed create can reopen after its callback drains");
		harness.expectEqual(rig.counters().disposeBuffersCalls, 1ul, "the failed create disposes target buffers after the callback drains");
		harness.expectEqual(rig.processor->closes, 1u, "the partial processor open closes after the callback drains");
		harness.expect(std::memcmp(oldInfos.data(), sentinel.data(), sentinel.size()) == 0,
			"the failed-create cleanup never writes through the expired host array");
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "the recovered stream disposes normally");
	}

	TEST_CASE(AsioTests, testFailedTargetCreateQuarantinesNotificationCallback)
	{
		FakeAsioConfig config;
		config.failCreateAfterCallbacks = 1;
		StreamOptions options;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		std::vector<ASIOBufferInfo> oldInfos = outputInfos(2);
		std::vector<ASIOBufferInfo> newInfos = outputInfos(2);
		failedCreateEnteredCallback = nullptr;
		failedCreateCallbackEntered = false;
		rig.fake->setCreateBuffersHookForTesting(&enterFailedCreateCallback);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "the target-failure quarantine fixture initializes");
		const MMRESULT timer = timeBeginPeriod(1);
		harness.expectEqual(rig.wrapper->createBuffers(oldInfos.data(), static_cast<long>(oldInfos.size()), 64, rig.host->callbacks()),
			ASE_HWMalfunction, "a target failure returns after the bounded notification quarantine wait");
		if (timer == TIMERR_NOERROR)
			timeEndPeriod(1);
		harness.require(failedCreateCallbackEntered, "the target started a notification callback before returning failure");
		harness.expectEqual(rig.processor->opens, 0u, "the processor never opens after the target create fails");
		std::memset(oldInfos.data(), 0xA5, oldInfos.size() * sizeof(ASIOBufferInfo));
		const std::vector<unsigned char> sentinel(oldInfos.size() * sizeof(ASIOBufferInfo), 0xA5);
		harness.expectEqual(rig.wrapper->createBuffers(newInfos.data(), static_cast<long>(newInfos.size()), 64, rig.host->callbacks()),
			ASE_InvalidMode, "a target failure cannot replace the host snapshot before its notification drains");
		eapo::asio::CallbackTrampolines::testLeave(failedCreateEnteredCallback);
		rig.fake->setCreateBuffersHookForTesting(nullptr);
		config.failCreateAfterCallbacks = 0;
		harness.requireEqual(rig.fake->configure(&config), S_OK, "the fake target is allowed to recover");
		harness.expectEqual(rig.wrapper->createBuffers(newInfos.data(), static_cast<long>(newInfos.size()), 64, rig.host->callbacks()),
			ASE_OK, "the target can reopen after its notification drains");
		harness.expectEqual(rig.processor->closes, 0u, "releasing a failed target create does not close an unopened processor");
		harness.expect(std::memcmp(oldInfos.data(), sentinel.data(), sentinel.size()) == 0,
			"target-failure cleanup never writes through the expired host array");
		harness.expectEqual(rig.wrapper->disposeBuffers(), ASE_OK, "the recovered target stream disposes normally");
		failedCreateEnteredCallback = nullptr;
		failedCreateCallbackEntered = false;
	}

	TEST_CASE(AsioTests, testPreferredBufferFollowsTheDeviceLimits)
	{
		FakeAsioConfig config;
		config.minSize = 32;
		config.maxSize = 512;
		config.preferredSize = 64;
		auto check = [&](unsigned chosen, long expected, const char* reason) {
			StreamOptions options;
			options.preferredBufferFrames = chosen;
			ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
			harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize the buffer size fixture");
			long minimum = 0, maximum = 0, preferred = 0, step = 0;
			harness.requireEqual(rig.wrapper->getBufferSize(&minimum, &maximum, &preferred, &step), ASE_OK, "query buffer sizes");
			harness.expectEqual(minimum, config.minSize, "keep the device minimum");
			harness.expectEqual(maximum, config.maxSize, "keep the device maximum");
			harness.expectEqual(step, config.granularity, "keep the device granularity");
			harness.expectEqual(preferred, expected, reason);
		};
		check(0, 64, "by default the device chooses the preferred size");
		check(256, 256, "offer the user's preferred size");
		check(4096, 512, "clamp to the device maximum");
		check(16, 32, "clamp to the device minimum");
		config.granularity = 64;
		config.preferredSize = 224;
		check(128, 96, "an exact tie between steps goes down");
		config.granularity = 48;
		config.maxSize = 310;
		check(256, 272, "round up to the nearest step from the minimum");
		check(512, 272, "the last whole step can be below the maximum");
		config.granularity = 0;
		check(128, 224, "zero granularity keeps the device preference");
		config.granularity = -1;
		config.minSize = config.maxSize = config.preferredSize = 128;
		check(256, 128, "a one-size device keeps its only size");
	}

	TEST_CASE(AsioTests, testPreferredBufferDoesNotOverrideTheApplication)
	{
		StreamOptions options;
		options.preferredBufferFrames = 512;
		ScriptedRig rig(manualRig, FakeAsioConfig(), options, asiotest::HostStub::Options());
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize for an explicit buffer size");
		long preferred = 0;
		harness.requireEqual(rig.wrapper->getBufferSize(nullptr, nullptr, &preferred, nullptr), ASE_OK, "ask only for the preference");
		harness.expectEqual(preferred, 512L, "the preference is independent of which other limits the host requests");
		rig.host->openChannels(1, 1);
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, 128), ASE_OK, "the application can choose a different size");
		harness.expectEqual(rig.counters().lastBufferSize, 128L, "the target receives the application's size");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose the application-sized buffers");
	}

	// ---- wrapper: data flow ----

	// #696: a playback entry on an interface with 20 inputs had the driver fill
	// all of them on every buffer switch, for nobody.
	TEST_CASE(AsioTests, testAPlaybackEntryOpensOnlyTheInputsTheApplicationUses)
	{
		constexpr long frames = 64;
		for (bool resampling : {false, true})
		{
			FakeAsioConfig config;
			config.inputChannels = 4;
			StreamOptions options;
			options.processInput = false;
			options.allowResampling = resampling;
			ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
			harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize a playback entry");
			if (resampling)
				harness.requireEqual(rig.wrapper->setSampleRate(44100.0), ASE_OK, "the application runs at another rate");

			rig.host->openChannelList({}, {1});
			harness.requireEqual(rig.host->createBuffers(rig.wrapper, frames), ASE_OK, "open one output and no input");
			harness.expectEqual(rig.counters().lastChannelCount, 2L, "the driver is asked for both outputs and no input");
			harness.requireEqual(rig.wrapper->start(), ASE_OK, "start without inputs");
			harness.requireEqual(rig.control()->pump(8), S_OK, "run without inputs");
			harness.expect(rig.host->switches() > 0, "the application plays");
			harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop without inputs");
			harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose without inputs");

			rig.host->openChannelList({2}, {0});
			harness.requireEqual(rig.host->createBuffers(rig.wrapper, frames), ASE_OK, "open one of four inputs");
			harness.expectEqual(rig.counters().lastChannelCount, 3L, "only the input in use is opened beside the outputs");
			harness.requireEqual(rig.wrapper->start(), ASE_OK, "start with one input");
			harness.requireEqual(rig.control()->pump(8), S_OK, "run with one input");
			harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop with one input");
			const std::vector<unsigned char>& heard = rig.host->inputRecord(0);
			harness.expect(std::any_of(heard.begin(), heard.end(), [](unsigned char byte) {return byte != 0;}), "the input in use carries the device's sound");
			if (!resampling)
				expectExactBytes(heard, supplied(rig.control(), 2), "and it is the third input's");
			harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose with one input");
		}

		FakeAsioConfig capture;
		capture.inputChannels = 3;
		capture.outputChannels = 0;
		StreamOptions pairs;
		pairs.processInput = false;
		pairs.loopbackChannels = 1;
		ScriptedRig rig(manualRig, capture, pairs, asiotest::HostStub::Options());
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize a capture-only device");
		rig.host->openChannelList({3}, {0});
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, frames), ASE_OK, "open only the loopback pair");
		harness.expectEqual(rig.counters().lastChannelCount, 1L, "one channel is opened for the device's buffer switch");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start the pair");
		harness.requireEqual(rig.control()->pump(4), S_OK, "run the pair");
		harness.expectEqual(rig.host->switches(), 4ul, "the pair runs on the device's buffer switch");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop the pair");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose the pair");
	}

	TEST_CASE(AsioTests, testLoopbackPairsFollowAllOtherChannels)
	{
		for (unsigned mode : {eapo::asio::loopbackNone, eapo::asio::loopbackBeforeConfig})
		{
			FakeAsioConfig config;
			config.sampleType = ASIOSTInt24LSB;
			StreamOptions options;
			options.loopback = mode;
			options.loopbackChannels = 3;
			ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
			harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize the loopback pairs");
			const long firstInput = mode == eapo::asio::loopbackNone ? 2 : 4;
			long inputs = 0, outputs = 0;
			harness.requireEqual(rig.wrapper->getChannels(&inputs, &outputs), ASE_OK, "count the loopback pairs");
			harness.expectEqual(inputs, firstInput + 3, "three inputs follow device and per-output inputs");
			harness.expectEqual(outputs, 5L, "three outputs follow the two physical outputs");
			if (mode != eapo::asio::loopbackNone)
			{
				ASIOChannelInfo info = {};
				info.isInput = ASIOTrue;
				info.channel = 3;
				harness.requireEqual(rig.wrapper->getChannelInfo(&info), ASE_OK, "read the last per-output input");
				harness.expect(std::strcmp(info.name, "Out 2 Loopback") == 0, "the per-output inputs keep their indices and are named after their output");
			}
			auto checkInfo = [&](bool opened) {
				for (long pair = 0; pair < 3; pair++)
				{
					for (bool input : {false, true})
					{
						ASIOChannelInfo info = {};
						info.isInput = input ? ASIOTrue : ASIOFalse;
						info.channel = (input ? firstInput : 2) + pair;
						harness.requireEqual(rig.wrapper->getChannelInfo(&info), ASE_OK, "read a loopback pair channel");
						harness.expectEqual(info.type, config.sampleType, "both ends use the device output type");
						harness.expectEqual(info.channelGroup, 0L, "the loopback pair is in group zero");
						harness.expect(info.name == std::string(input ? "EQ ASIO Loopback In " : "EQ ASIO Loopback Out ") + std::to_string(pair + 1),
							"the two ends of a pair are named In and Out");
						harness.expectEqual(info.isActive, opened && pair == (input ? 2 : 1) ? ASIOTrue : ASIOFalse,
							"each end is active only if the application opened it");
					}
				}
			};
			checkInfo(false);
			rig.host->openChannelList({firstInput + 3}, {2});
			harness.expectEqual(rig.host->createBuffers(rig.wrapper, loopbackTestFrames), ASE_InvalidParameter, "reject an input past the pairs");
			rig.host->openChannelList({firstInput}, {5});
			harness.expectEqual(rig.host->createBuffers(rig.wrapper, loopbackTestFrames), ASE_InvalidParameter, "reject an output past the pairs");
			rig.host->openChannelList({firstInput + 2}, {3});
			harness.requireEqual(rig.host->createBuffers(rig.wrapper, loopbackTestFrames), ASE_OK, "open just two unmatched ends");
			checkInfo(true);
			harness.expectEqual(rig.counters().lastChannelCount, 4L, "the target sees just its own channels");
			harness.expectEqual(rig.processor->openedWith.channelCount(Direction::Input), 2u, "the engine sees two inputs");
			harness.expectEqual(rig.processor->openedWith.channelCount(Direction::Output), 2u, "the engine sees two outputs");
			harness.requireEqual(rig.wrapper->start(), ASE_OK, "start the unmatched ends");
			harness.requireEqual(rig.control()->pump(4), S_OK, "pump the unmatched ends");
			harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop the unmatched ends");
			const std::vector<unsigned char> silent(4 * loopbackTestFrames * 3, 0);
			expectExactBytes(rig.host->inputRecord(0), silent, "an unmatched input stays silent");
			for (long channel = 0; channel < 2; channel++)
				expectExactBytes(captured(rig.control(), channel), silent, "an unmatched output never reaches the device");
			harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose the unmatched ends");
			checkInfo(false);
		}
	}

	TEST_CASE(AsioTests, testLoopbackPairsKeepTheApplicationRampAlongsideThePhysicalCopies)
	{
		const unsigned before = eapo::asio::loopbackBeforeConfig, after = eapo::asio::loopbackAfterConfig;
		expectBeforeConfigLoopback(runLoopback(before, true, false, true), loopbackTestFrames, "before EQ with pairs");
		expectAfterConfigLoopback(runLoopback(after, false, false, true), "after EQ with pairs");
		expectBeforeConfigLoopback(runLoopback(before, false, true, true), 64, "resampled before EQ with pairs");
		const LoopbackRun converted = runLoopback(after, true, true, true);
		harness.expect(std::all_of(converted.input.begin(), converted.input.end(), [](float sample) {return sample == 0.0f;}),
			"only the after-EQ copy is silent while converting the rate");
		expectBeforeConfigLoopback(runPipelinedLoopback(before, true), loopbackTestFrames, "pipelined before EQ with pairs");
		expectPipelinedAfterConfigLoopback(runPipelinedLoopback(after, true), "pipelined after EQ with pairs");
	}

	TEST_CASE(AsioTests, testLoopbackPairsKeepFloat64BitsAndRestartSilentOnACaptureDevice)
	{
		for (bool resampling : {false, true})
		{
			FakeAsioConfig config;
			config.outputChannels = 0;
			config.sampleType = ASIOSTInt24LSB;
			StreamOptions options;
			options.loopbackChannels = 3;
			options.float64Samples = true;
			options.allowResampling = resampling;
			asiotest::HostStub::Options hostOptions;
			hostOptions.callOutputReady = true;
			ScriptedRig rig(manualRig, config, options, hostOptions);
			harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize a capture-only device");
			if (resampling)
				harness.requireEqual(rig.wrapper->setSampleRate(44100.0), ASE_OK, "convert the capture device rate");
			for (bool input : {false, true})
			{
				ASIOChannelInfo info = {};
				info.isInput = input ? ASIOTrue : ASIOFalse;
				info.channel = input ? 2 : 0;
				harness.requireEqual(rig.wrapper->getChannelInfo(&info), ASE_OK, "read a capture device loopback pair");
				harness.expectEqual(info.type, static_cast<long>(ASIOSTFloat64LSB), "the pair uses Float64 in both directions");
			}
			rig.host->openChannelList({4, 2, 3}, {1, 2, 0});
			harness.requireEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_OK, "open pairs on a capture device");
			rig.host->onSwitch = [](asiotest::HostStub& host, long index) {
				for (const ASIOBufferInfo& info : host.infos())
				{
					if (info.isInput != ASIOFalse)
						continue;
					for (long frame = 0; frame < 64; frame++)
						static_cast<double*>(info.buffers[index])[frame] = loopbackRampValue(host.switches() - 1, info.channelNum, frame) + 0x1p-50;
				}
			};
			for (int run = 0; run < 2; run++)
			{
				const unsigned long first = rig.host->switches();
				harness.requireEqual(rig.wrapper->start(), ASE_OK, "start the Float64 pairs");
				harness.requireEqual(rig.control()->pump(8), S_OK, "pump the Float64 pairs");
				const unsigned long end = rig.host->switches();
				harness.require(end > first + 2, "the capture device clocks the pairs");
				if (resampling && run == 1)
				{
					harness.requireEqual(rig.control()->raiseSampleRateChange(96000.0), S_OK, "invalidate the bridge rate");
					harness.requireEqual(rig.control()->pump(4), S_OK, "pump the stale bridge");
					harness.require(rig.host->switches() > end, "the stale bridge still calls the application");
				}
				harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop the Float64 pairs");
				for (size_t slot = 0; slot < 3; slot++)
				{
					const long channel = rig.host->infos()[slot].channelNum - 2;
					std::vector<double> expected(static_cast<size_t>(rig.host->switches() - first) * 64, 0.0);
					for (unsigned long period = first + 1; period < end; period++)
					{
						for (long frame = 0; frame < 64; frame++)
							expected[(period - first) * 64 + frame] = loopbackRampValue(period - 1, channel, frame) + 0x1p-50;
					}
					const auto& bytes = rig.host->inputRecord(slot);
					harness.requireEqual(bytes.size(), static_cast<size_t>(rig.host->switches()) * 64 * sizeof(double), "every Float64 block arrived");
					harness.expect(std::memcmp(&bytes[static_cast<size_t>(first) * 64 * sizeof(double)], expected.data(), expected.size() * sizeof(double)) == 0,
						"Float64 pairs preserve every bit, with silence at each start and while stale");
				}
			}
			harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose the Float64 pairs");
		}
	}

	TEST_CASE(AsioTests, testLoopbackOffLeavesTheChannelsAsTheTargetHasThem)
	{
		FakeAsioConfig config;
		config.inputChannels = 2;
		config.outputChannels = 2;
		StreamOptions options;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		long inputs = -1, outputs = -1;
		harness.requireEqual(rig.wrapper->getChannels(&inputs, &outputs), ASE_OK, "read channels with loopback off");
		harness.expectEqual(inputs, 2L, "loopback off keeps the two target inputs");
		harness.expectEqual(outputs, 2L, "loopback off keeps the two target outputs");
		ASIOChannelInfo info = {};
		info.channel = 1;
		info.isInput = ASIOTrue;
		harness.requireEqual(rig.wrapper->getChannelInfo(&info), ASE_OK, "read the target input name with loopback off");
		harness.expect(std::strcmp(info.name, "In 2") == 0, "loopback off keeps the target input name");
		info = {};
		info.channel = 2;
		info.isInput = ASIOTrue;
		harness.expectEqual(rig.wrapper->getChannelInfo(&info), ASE_InvalidParameter,
			"loopback off does not admit an input after the target inputs");
	}

	TEST_CASE(AsioTests, testLoopbackAddsOneInputPerOutputNamedAfterIt)
	{
		FakeAsioConfig config;
		config.inputChannels = 2;
		config.outputChannels = 2;
		config.sampleType = ASIOSTInt24LSB;
		StreamOptions options;
		options.loopback = eapo::asio::loopbackBeforeConfig;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		long inputs = -1, outputs = -1;
		harness.requireEqual(rig.wrapper->getChannels(&inputs, &outputs), ASE_OK, "read channels with loopback on");
		harness.expectEqual(inputs, 4L, "two outputs add two loopback inputs after the target inputs");
		harness.expectEqual(outputs, 2L, "loopback does not change the output count");
		ASIOChannelInfo loopback = {};
		loopback.channel = 2;
		loopback.isInput = ASIOTrue;
		harness.requireEqual(rig.wrapper->getChannelInfo(&loopback), ASE_OK, "read the first loopback channel");
		harness.expect(std::strcmp(loopback.name, "Out 1 Loopback") == 0, "the first loopback input is named after output one");
		harness.expectEqual(loopback.type, static_cast<long>(ASIOSTInt24LSB), "the loopback input uses its output sample type");
		harness.expectEqual(loopback.channelGroup, 0L, "the loopback input is in channel group zero");
		ASIOChannelInfo output = {};
		output.channel = 0;
		output.isInput = ASIOFalse;
		harness.requireEqual(rig.wrapper->getChannelInfo(&output), ASE_OK, "read output one beside its loopback");
		harness.expectEqual(loopback.isActive, output.isActive, "the loopback active flag follows its output");
		rig.host->openChannelList({2}, {0});
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize loopback channel metadata stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, loopbackTestFrames), ASE_OK,
			"open the first loopback input");
		loopback = {};
		loopback.channel = 2;
		loopback.isInput = ASIOTrue;
		output = {};
		output.channel = 0;
		output.isInput = ASIOFalse;
		harness.requireEqual(rig.wrapper->getChannelInfo(&loopback), ASE_OK, "read the open loopback channel");
		harness.requireEqual(rig.wrapper->getChannelInfo(&output), ASE_OK, "read the open target output");
		harness.expectEqual(loopback.isActive, output.isActive, "an open loopback follows the open output active flag");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose loopback metadata buffers");

		StreamOptions floatOptions;
		floatOptions.loopback = eapo::asio::loopbackBeforeConfig;
		floatOptions.float64Samples = true;
		ScriptedRig floatRig(manualRig, config, floatOptions, asiotest::HostStub::Options());
		ASIOChannelInfo floatLoopback = {};
		floatLoopback.channel = 2;
		floatLoopback.isInput = ASIOTrue;
		harness.requireEqual(floatRig.wrapper->getChannelInfo(&floatLoopback), ASE_OK, "read a Float64 loopback channel");
		harness.expectEqual(floatLoopback.type, static_cast<long>(ASIOSTFloat64LSB),
			"the Float64 option applies to loopback inputs");

		ScriptedRig invalidRig(manualRig, config, options, asiotest::HostStub::Options());
		invalidRig.host->openChannelList({4}, {0});
		harness.requireEqual(invalidRig.wrapper->init(nullptr), ASIOTrue, "initialize invalid loopback channel stream");
		harness.expectEqual(invalidRig.host->createBuffers(invalidRig.wrapper, loopbackTestFrames), ASE_InvalidParameter,
			"an input after the two target and two loopback inputs is refused");
	}

	TEST_CASE(AsioTests, testLoopbackBeforeTheConfigCarriesTheApplicationOutputOneBufferLater)
	{
		const LoopbackRun run = runLoopback(eapo::asio::loopbackBeforeConfig, false);
		expectBeforeConfigLoopback(run, loopbackTestFrames, "before-config loopback");
	}

	TEST_CASE(AsioTests, testLoopbackAfterTheConfigCarriesWhatTheDeviceGot)
	{
		const LoopbackRun run = runLoopback(eapo::asio::loopbackAfterConfig, false);
		expectAfterConfigLoopback(run, "after-config loopback");
	}

	TEST_CASE(AsioTests, testLoopbackBeforeTheConfigStaysOneBufferBehindWithThePipelinedDaemon)
	{
		const LoopbackRun run = runPipelinedLoopback(eapo::asio::loopbackBeforeConfig);
		expectBeforeConfigLoopback(run, loopbackTestFrames, "pipelined before-config loopback");
	}

	TEST_CASE(AsioTests, testLoopbackAfterTheConfigFollowsThePreviousDeviceBufferWithThePipelinedDaemon)
	{
		const LoopbackRun run = runPipelinedLoopback(eapo::asio::loopbackAfterConfig);
		expectPipelinedAfterConfigLoopback(run, "pipelined after-config loopback");
	}

	TEST_CASE(AsioTests, testLoopbackIsTheSameForAHostThatCallsOutputReady)
	{
		const LoopbackRun before = runLoopback(eapo::asio::loopbackBeforeConfig, true);
		expectBeforeConfigLoopback(before, loopbackTestFrames, "outputReady before-config loopback");
		harness.expectEqual(before.targetOutputReadyCalls, before.hostSwitches,
			"before-config outputReady reaches the target once per application call");
		const LoopbackRun after = runLoopback(eapo::asio::loopbackAfterConfig, true);
		expectAfterConfigLoopback(after, "outputReady after-config loopback");
		harness.expectEqual(after.targetOutputReadyCalls, after.hostSwitches,
			"after-config outputReady reaches the target once per application call");
	}

	TEST_CASE(AsioTests, testLoopbackNeverReachesTheTargetOrTheEngine)
	{
		FakeAsioConfig config;
		config.inputChannels = 2;
		config.outputChannels = 2;
		StreamOptions options;
		options.loopback = eapo::asio::loopbackBeforeConfig;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.host->openChannelList({2, 3}, {0});
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize isolated loopback stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, loopbackTestFrames), ASE_OK,
			"create isolated loopback buffers");
		const FakeAsioCounters counters = rig.counters();
		harness.expectEqual(counters.lastChannelCount, 4L,
			"the target receives only its two inputs and two outputs");
		harness.expectEqual(rig.processor->openedWith.channelCount(Direction::Input), 2u,
			"the processor receives only the target inputs");
		harness.expectEqual(rig.processor->openedWith.channelCount(Direction::Output), 2u,
			"the processor receives only the target outputs");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start isolated loopback stream");
		harness.requireEqual(rig.control()->pump(2), S_OK, "pump isolated loopback stream");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop isolated loopback stream");
		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		const std::vector<float> unopened = decode(codec, rig.host->inputRecord(1));
		harness.expect(std::all_of(unopened.begin(), unopened.end(), [](float sample) {return sample == 0.0f;}),
			"the loopback input for an unopened application output stays silent");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose isolated loopback buffers");
	}

	TEST_CASE(AsioTests, testLoopbackAfterTheConfigIsSilentWhileResampling)
	{
		const LoopbackRun run = runLoopback(eapo::asio::loopbackAfterConfig, false, true);
		harness.require(run.hostSwitches > 2, "resampling produces several application calls");
		harness.requireEqual(run.input.size(), static_cast<size_t>(run.hostSwitches) * 64u,
			"resampled after-config loopback records every application call");
		harness.expect(std::all_of(run.input.begin(), run.input.end(), [](float sample) {return sample == 0.0f;}),
			"after-config loopback stays silent when application and device rates differ");
	}

	TEST_CASE(AsioTests, testLoopbackBeforeTheConfigFollowsTheApplicationWhileResampling)
	{
		const LoopbackRun run = runLoopback(eapo::asio::loopbackBeforeConfig, false, true);
		harness.require(run.hostSwitches > 2, "resampling produces several application loopback calls");
		expectBeforeConfigLoopback(run, 64, "resampled before-config loopback");
	}

	TEST_CASE(AsioTests, testLoopbackStartsSilentAfterARestart)
	{
		loopbackRampFrames = loopbackTestFrames;
		FakeAsioConfig config;
		config.inputChannels = 0;
		config.outputChannels = 1;
		StreamOptions options;
		options.processInput = false;
		options.loopback = eapo::asio::loopbackBeforeConfig;
		asiotest::HostStub::Options hostOptions;
		hostOptions.outputSeed = 0;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		rig.host->openChannelList({0}, {0});
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize restart loopback stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, loopbackTestFrames), ASE_OK,
			"create restart loopback buffers");
		rig.host->onSwitch = &writeLoopbackRamp;
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start the first loopback run");
		harness.requireEqual(rig.control()->pump(2), S_OK, "pump the first loopback run");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop the first loopback run");
		const size_t firstRunBytes = rig.host->inputRecord(0).size();
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "restart the loopback stream");
		harness.requireEqual(rig.control()->pump(1), S_OK, "pump the restarted loopback stream");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop the restarted loopback stream");
		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		const std::vector<float> input = decode(codec, rig.host->inputRecord(0));
		harness.requireEqual(rig.host->inputRecord(0).size(),
			firstRunBytes + static_cast<size_t>(codec.bytesPerSample * loopbackTestFrames),
			"the restart appends one loopback block");
		const size_t restartFrame = firstRunBytes / codec.bytesPerSample;
		harness.expect(std::all_of(input.begin() + restartFrame, input.end(), [](float sample) {return sample == 0.0f;}),
			"the first loopback block after restart is silent");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose restart loopback buffers");
	}

	TEST_CASE(AsioTests, testFloat64SamplesAreReportedForEveryChannel)
	{
		FakeAsioConfig config;
		config.inputChannels = 2;
		config.outputChannels = 3;
		config.sampleType = ASIOSTInt24LSB;
		StreamOptions options;
		options.float64Samples = true;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		AsioWrapper* wrapper = rig.wrapper;
		harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "initialize the Float64-reporting wrapper");

		const auto checkChannels = [&](const std::string& state) {
			for (int direction = 0; direction < 2; direction++)
			{
				const bool input = direction != 0;
				const long count = input ? config.inputChannels : config.outputChannels;
				for (long channel = 0; channel < count; channel++)
				{
					ASIOChannelInfo targetInfo = {};
					targetInfo.channel = channel;
					targetInfo.isInput = input ? ASIOTrue : ASIOFalse;
					harness.requireEqual(rig.fake->getChannelInfo(&targetInfo), ASE_OK,
						state + " target channel info");
					ASIOChannelInfo hostInfo = {};
					hostInfo.channel = channel;
					hostInfo.isInput = input ? ASIOTrue : ASIOFalse;
					harness.requireEqual(wrapper->getChannelInfo(&hostInfo), ASE_OK,
						state + " wrapper channel info");
					harness.expectEqual(hostInfo.type, static_cast<long>(ASIOSTFloat64LSB),
						state + " reports Float64LSB");
					harness.expectEqual(hostInfo.isActive, targetInfo.isActive,
						state + " keeps the target active flag");
					harness.expectEqual(hostInfo.channelGroup, targetInfo.channelGroup,
						state + " keeps the target channel group");
					harness.expect(std::strcmp(hostInfo.name, targetInfo.name) == 0,
						state + " keeps the target channel name");
				}
			}
		};

		checkChannels("before createBuffers");
		harness.expectEqual(wrapper->getChannelInfo(nullptr), ASE_InvalidParameter,
			"a null channel-info pointer is forwarded to the target");
		rig.host->openChannels(config.inputChannels, config.outputChannels);
		harness.requireEqual(rig.host->createBuffers(wrapper, 16), ASE_OK, "prepare Float64-reporting buffers");
		checkChannels("while prepared");
		harness.requireEqual(wrapper->start(), ASE_OK, "start Float64-reporting buffers");
		checkChannels("while running");
		harness.requireEqual(wrapper->stop(), ASE_OK, "stop Float64-reporting buffers");
		harness.requireEqual(wrapper->disposeBuffers(), ASE_OK, "dispose Float64-reporting buffers");
		checkChannels("after disposeBuffers");

		StreamOptions targetTypeOptions;
		ScriptedRig targetTypeRig(manualRig, config, targetTypeOptions, asiotest::HostStub::Options());
		for (int direction = 0; direction < 2; direction++)
		{
			const bool input = direction != 0;
			const long count = input ? config.inputChannels : config.outputChannels;
			for (long channel = 0; channel < count; channel++)
			{
				ASIOChannelInfo info = {};
				info.channel = channel;
				info.isInput = input ? ASIOTrue : ASIOFalse;
				harness.requireEqual(targetTypeRig.wrapper->getChannelInfo(&info), ASE_OK,
					"default wrapper channel info");
				harness.expectEqual(info.type, static_cast<long>(ASIOSTInt24LSB),
					"without the option the application sees Int24LSB");
			}
		}
	}

	TEST_CASE(AsioTests, testFloat64SamplesReachTheTargetProcessed)
	{
		constexpr long testFrames = 16;
		constexpr long testPeriods = 3;
		FakeAsioConfig config;
		config.sampleType = ASIOSTInt32LSB;
		config.seed = 11;
		config.fullPrecision = 1;
		StreamOptions options;
		options.float64Samples = true;
		asiotest::HostStub::Options hostOptions;
		hostOptions.outputSeed = 7;
		hostOptions.fullPrecision = true;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		rig.processor->gain = 0.5f;
		rig.host->openChannels(2, 2);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize the converted processed stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, testFrames), ASE_OK,
			"create the converted processed stream");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start the converted processed stream");
		harness.requireEqual(rig.control()->pump(testPeriods), S_OK, "pump the converted processed stream");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop the converted processed stream");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose the converted processed stream");

		for (long channel = 0; channel < 2; channel++)
		{
			std::vector<double> expectedOutput(static_cast<size_t>(testFrames * testPeriods));
			for (size_t sample = 0; sample < expectedOutput.size(); sample++)
				expectedOutput[sample] = 0.5 * rig.host->outputValue(channel, sample);
			expectExactBytes(captured(rig.control(), channel), oracleEncoded(ASIOSTInt32LSB, expectedOutput),
				"processed Float64 output reaches Int32 target channel " + std::to_string(channel));

			std::vector<double> expectedInput = oracleDecoded(ASIOSTInt32LSB, supplied(rig.control(), channel));
			for (double& sample : expectedInput)
				sample *= 0.5;
			expectExactBytes(rig.host->inputRecord(static_cast<size_t>(channel)),
				oracleEncoded(ASIOSTFloat64LSB, expectedInput),
				"processed Int32 input reaches Float64 host channel " + std::to_string(channel));
		}
	}

	TEST_CASE(AsioTests, testFloat64SamplesFallBackConverted)
	{
		constexpr long testFrames = 16;
		FakeAsioConfig config;
		config.inputChannels = 1;
		config.outputChannels = 1;
		config.sampleType = ASIOSTInt24LSB;
		config.seed = 11;
		config.fullPrecision = 1;
		StreamOptions options;
		options.processInput = false;
		options.float64Samples = true;
		asiotest::HostStub::Options hostOptions;
		hostOptions.outputSeed = 7;
		hostOptions.sampleType = ASIOSTFloat64LSB;
		hostOptions.fullPrecision = true;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		rig.processor->gain = 0.5f;
		rig.processor->script = {Outcome::Processed, Outcome::LateDropped, Outcome::Processed};
		rig.host->openChannels(1, 1);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize the converted fallback stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, testFrames), ASE_OK,
			"create the converted fallback stream");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start the converted fallback stream");
		harness.requireEqual(rig.control()->pump(3), S_OK, "pump the converted fallback stream");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop the converted fallback stream");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose the converted fallback stream");

		std::vector<double> expectedOutput(static_cast<size_t>(testFrames * 3));
		for (size_t sample = 0; sample < expectedOutput.size(); sample++)
		{
			const size_t period = sample / static_cast<size_t>(testFrames);
			const double gain = period == 1 ? 1.0 : 0.5;
			expectedOutput[sample] = gain * rig.host->outputValue(0, sample);
		}
		expectExactBytes(captured(rig.control(), 0), oracleEncoded(ASIOSTInt24LSB, expectedOutput),
			"late Float64 output is converted without processing between processed periods");
		std::vector<double> expectedInput = oracleDecoded(ASIOSTInt24LSB, supplied(rig.control(), 0));
		expectExactBytes(rig.host->inputRecord(0), oracleEncoded(ASIOSTFloat64LSB, expectedInput),
			"disabled Int24 input is converted to Float64");

		FakeAsioDriver* fake = new FakeAsioDriver();
		harness.requireEqual(fake->configure(&config), S_OK, "configure the passthrough conversion target");
		StreamOptions passthroughOptions;
		passthroughOptions.float64Samples = true;
		AsioWrapper* wrapper = asiotest::wrapFake(fake, testWrapperClsid,
			passthroughOptions, std::make_unique<PassthroughProcessor>());
		std::vector<unsigned char> passthroughInput;
		std::vector<unsigned char> passthroughSupplied;
		{
			asiotest::HostStub host(hostOptions);
			host.openChannels(1, 1);
			harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "initialize the passthrough conversion stream");
			harness.requireEqual(host.createBuffers(wrapper, testFrames), ASE_OK, "create the passthrough conversion stream");
			harness.requireEqual(wrapper->start(), ASE_OK, "start the passthrough conversion stream");
			harness.requireEqual(fake->pump(2), S_OK, "pump the passthrough conversion stream");
			harness.requireEqual(wrapper->stop(), ASE_OK, "stop the passthrough conversion stream");
			harness.requireEqual(wrapper->disposeBuffers(), ASE_OK, "dispose the passthrough conversion stream");
			const std::vector<unsigned char> passthroughOutput = captured(fake, 0);
			passthroughInput = host.inputRecord(0);
			passthroughSupplied = supplied(fake, 0);
			std::vector<double> passthroughValues(static_cast<size_t>(testFrames * 2));
			for (size_t sample = 0; sample < passthroughValues.size(); sample++)
				passthroughValues[sample] = host.outputValue(0, sample);
			expectExactBytes(passthroughOutput, oracleEncoded(ASIOSTInt24LSB, passthroughValues),
				"passthrough Float64 output is converted to Int24");
		}
		expectExactBytes(passthroughInput,
			oracleEncoded(ASIOSTFloat64LSB, oracleDecoded(ASIOSTInt24LSB, passthroughSupplied)),
			"passthrough Int24 input is converted to Float64");
		wrapper->Release();
	}

	TEST_CASE(AsioTests, testFloat64SamplesUnopenedChannelsSeeSilence)
	{
		FakeAsioConfig config;
		config.outputChannels = 4;
		StreamOptions options;
		options.processInput = false;
		options.float64Samples = true;
		asiotest::HostStub::Options hostOptions;
		hostOptions.fullPrecision = true;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		rig.processor->gain = 1.0f;
		rig.host->openChannelList({}, {0, 2});
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize Float64 unopened-channel stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, 16), ASE_OK,
			"create Float64 unopened-channel stream");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start Float64 unopened-channel stream");
		harness.requireEqual(rig.control()->pump(2), S_OK, "pump Float64 unopened-channel stream");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop Float64 unopened-channel stream");
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose Float64 unopened-channel stream");
		std::vector<double> unopened = oracleDecoded(config.sampleType, captured(rig.control(), 1));
		harness.expect(std::all_of(unopened.begin(), unopened.end(), [](double sample) {return sample == 0.0;}),
			"an unopened target channel is silent with Float64 host buffers");
		std::vector<double> opened = oracleDecoded(config.sampleType, captured(rig.control(), 2));
		harness.expect(std::any_of(opened.begin(), opened.end(), [](double sample) {return sample != 0.0;}),
			"an opened target channel carries its Float64 host signal");
	}

	TEST_CASE(AsioTests, testProcessedInputSkipsUnopenedHostChannels)
	{
		FakeAsioConfig config;
		config.inputChannels = 4;
		config.sampleType = ASIOSTInt24LSB;
		StreamOptions options;
		options.float64Samples = true;
		options.processOutput = false;
		ScriptedRig rig(manualRig, config, options, {});
		rig.host->openChannelList({0, 2}, {});
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize sparse input stream");
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, 16), ASE_OK, "create sparse input stream");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "start sparse input stream");
		harness.requireEqual(rig.control()->pump(2), S_OK, "pump both sparse input buffer halves");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop sparse input stream");
		harness.expectEqual(rig.processor->calls, 2u, "input processing remains enabled for sparse host channels");
		harness.expectEqual(rig.processor->openedWith.channelCount(Direction::Input), 4u,
			"all physical input channels enter the processor");
		for (size_t opened = 0; opened < 2; opened++)
		{
			const long channel = static_cast<long>(opened * 2);
			std::vector<double> expected = oracleDecoded(config.sampleType, supplied(rig.control(), channel));
			for (double& sample : expected)
				sample *= 0.5;
			expectExactBytes(rig.host->inputRecord(opened), oracleEncoded(ASIOSTFloat64LSB, expected),
				"processed input reaches its opened host channel despite the unopened channels");
		}
		harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose sparse input stream");
	}

	TEST_CASE(AsioTests, testNoAudioOutcomesPreserveOriginalsAcrossDifferentCodecsInBothDirections)
	{
		for (const Direction direction : {Direction::Input, Direction::Output})
		{
			for (const Outcome outcome : {Outcome::Off, Outcome::LateDropped, Outcome::Gone})
			{
				FakeAsioConfig config;
				config.inputChannels = 1;
				config.outputChannels = 1;
				config.sampleType = ASIOSTInt24LSB;
				config.fullPrecision = 1;
				StreamOptions options;
				options.float64Samples = true;
				options.processInput = direction == Direction::Input;
				options.processOutput = direction == Direction::Output;
				asiotest::HostStub::Options hostOptions;
				hostOptions.fullPrecision = true;
				ScriptedRig rig(manualRig, config, options, hostOptions);
				rig.processor->mutateOnFailure = true;
				rig.processor->script = {outcome, outcome};
				rig.host->openChannels(1, 1);
				harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize no-audio conversion stream");
				harness.requireEqual(rig.host->createBuffers(rig.wrapper, 16), ASE_OK, "create no-audio conversion stream");
				harness.requireEqual(rig.wrapper->start(), ASE_OK, "start no-audio conversion stream");
				harness.requireEqual(rig.control()->pump(2), S_OK, "pump both no-audio conversion buffer halves");
				harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop no-audio conversion stream");
				harness.expectEqual(rig.processor->calls, outcome == Outcome::Gone ? 1u : 2u,
					"each enabled direction returns the outcome and Gone suppresses the next call");
				std::vector<double> expectedOutput(32);
				for (size_t sample = 0; sample < expectedOutput.size(); sample++)
					expectedOutput[sample] = rig.host->outputValue(0, sample);
				expectExactBytes(captured(rig.control(), 0), oracleEncoded(config.sampleType, expectedOutput),
					"original Float64 output reaches the Int24 device without the failed processor's gain");
				expectExactBytes(rig.host->inputRecord(0),
					oracleEncoded(ASIOSTFloat64LSB, oracleDecoded(config.sampleType, supplied(rig.control(), 0))),
					"original Int24 input reaches the Float64 host without the failed processor's gain");
				harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose no-audio conversion stream");
			}
		}
	}

	TEST_CASE(AsioTests, testStaleDirectStreamsPreserveBothOriginalDirectionsAndCountOnlyEnabledDirections)
	{
		for (const bool processOutput : {false, true})
		{
			FakeAsioConfig config;
			config.inputChannels = 1;
			config.outputChannels = 1;
			config.sampleType = ASIOSTInt24LSB;
			StreamOptions options;
			options.float64Samples = true;
			options.processOutput = processOutput;
			ScriptedRig rig(manualRig, config, options, {});
			rig.host->openChannels(1, 1);
			harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize stale direct stream");
			harness.requireEqual(rig.host->createBuffers(rig.wrapper, 16), ASE_OK, "create stale direct stream");
			harness.requireEqual(rig.wrapper->start(), ASE_OK, "start stale direct stream");
			harness.requireEqual(rig.control()->raiseSampleRateChange(96000), S_OK, "mark direct format stale");
			harness.requireEqual(rig.control()->pump(2), S_OK, "pump both stale direct buffer halves");
			harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop stale direct stream");
			harness.expectEqual(rig.processor->calls, 0u, "stale directions never run the processor");
			harness.expectEqual(rig.wrapper->stats().staleBlocks, processOutput ? 4ull : 2ull,
				"stale blocks count once per enabled direction per period");
			expectExactBytes(rig.host->inputRecord(0),
				oracleEncoded(ASIOSTFloat64LSB, oracleDecoded(config.sampleType, supplied(rig.control(), 0))),
				"stale input passes the original samples to the host");
			std::vector<double> expectedOutput(32);
			for (size_t sample = 0; sample < expectedOutput.size(); sample++)
				expectedOutput[sample] = rig.host->outputValue(0, sample);
			expectExactBytes(captured(rig.control(), 0), oracleEncoded(config.sampleType, expectedOutput),
				"stale output passes the original samples to the device");
			harness.requireEqual(rig.wrapper->disposeBuffers(), ASE_OK, "dispose stale direct stream");
		}
	}

	TEST_CASE(AsioTests, testFloat64SamplesLeaveDsdAlone)
	{
		FakeAsioConfig config;
		config.sampleType = ASIOSTDSDInt8LSB1;
		StreamOptions options;
		options.float64Samples = true;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		ASIOChannelInfo info = {};
		info.channel = 0;
		info.isInput = ASIOFalse;
		harness.requireEqual(rig.wrapper->getChannelInfo(&info), ASE_OK, "read a DSD channel with the Float64 option");
		harness.expectEqual(info.type, static_cast<long>(ASIOSTDSDInt8LSB1), "DSD is reported unchanged");
		rig.host->openChannels(1, 1);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "initialize the DSD wrapper");
		harness.expectEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_InvalidMode,
			"DSD is still refused at createBuffers");
	}

	TEST_CASE(AsioTests, testOutputAndInputAreProcessed)
	{
		FakeAsioConfig config;
		config.seed = 11;
		StreamOptions options;
		asiotest::HostStub::Options hostOptions;
		hostOptions.outputSeed = 7;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		rig.processor->gain = 0.5f;
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(2, 2);
		harness.require(w->init(nullptr) == ASIOTrue, "init");
		harness.require(rig.host->createBuffers(w, 64) == ASE_OK, "createBuffers");
		harness.require(w->start() == ASE_OK, "start");
		rig.control()->pump(4);
		w->stop();
		w->disposeBuffers();

		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		for (long c = 0; c < 2; c++)
		{
			std::vector<float> out = decode(codec, captured(rig.control(), c));
			harness.requireEqual(out.size(), static_cast<size_t>(4 * 64), "four periods reached output " + std::to_string(c));
			for (size_t n = 0; n < out.size(); n++)
			{
				const float expected = quantized(codec, rig.host->outputSample(c, n)) * 0.5f;
				if (std::fabs(out[n] - expected) > 1e-6f)
				{
					harness.expect(false, "output " + std::to_string(c) + " sample " + std::to_string(n) + " is the host signal at half gain");
					break;
				}
			}
			std::vector<float> in = decode(codec, rig.host->inputRecord(static_cast<size_t>(c)));
			harness.requireEqual(in.size(), static_cast<size_t>(4 * 64), "four periods reached the host from input " + std::to_string(c));
			for (size_t n = 0; n < in.size(); n++)
			{
				const float expected = quantized(codec, FakeAsioDriver::generatorSample(config.seed, c, n)) * 0.5f;
				if (std::fabs(in[n] - expected) > 1e-6f)
				{
					harness.expect(false, "input " + std::to_string(c) + " sample " + std::to_string(n) + " is the target signal at half gain");
					break;
				}
			}
		}
		harness.expectEqual(rig.processor->calls, 8u, "process ran once per direction per period");
		harness.expectEqual(rig.wrapper->stats().blocks[0], 4ull, "output blocks were counted");
		harness.expectEqual(rig.wrapper->stats().blocks[1], 4ull, "input blocks were counted");
		harness.expectEqual(rig.wrapper->stats().late[0] + rig.wrapper->stats().late[1], 0ull, "nothing was late");
		harness.expectEqual(rig.counters().timeInfoSwitches, 4ul, "the target used the time-info switch");
		harness.expectEqual(rig.host->timeInfoSwitches(), 4ul, "the host received the time-info switch");
	}

	TEST_CASE(AsioTests, testFirstBlockIsAlreadyProcessed)
	{
		FakeAsioConfig config;
		StreamOptions options;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.processor->gain = 0.25f;
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(0, 1);
		w->init(nullptr);
		rig.host->createBuffers(w, 32);
		w->start();
		rig.control()->pump(1);
		w->stop();
		w->disposeBuffers();

		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		std::vector<float> out = decode(codec, captured(rig.control(), 0));
		harness.requireEqual(out.size(), static_cast<size_t>(32), "one period was captured");
		bool allProcessed = true;
		for (size_t n = 0; n < out.size(); n++)
		{
			const float expected = quantized(codec, rig.host->outputSample(0, n)) * 0.25f;
			if (std::fabs(out[n] - expected) > 1e-6f)
				allProcessed = false;
		}
		harness.expect(allProcessed, "the very first block leaves the wrapper processed");
	}

	TEST_CASE(AsioTests, testLateAndOffPassThrough)
	{
		FakeAsioConfig config;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.processor->gain = 0.5f;
		rig.processor->script = {Outcome::Processed, Outcome::LateDropped, Outcome::Processed};
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(1, 1);
		w->init(nullptr);
		rig.host->createBuffers(w, 16);
		harness.expectEqual(rig.processor->openedWith.channels[1], 0u, "a disabled input direction opens with zero channels");
		w->start();
		rig.control()->pump(3);
		w->stop();
		w->disposeBuffers();

		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		std::vector<float> out = decode(codec, captured(rig.control(), 0));
		harness.requireEqual(out.size(), static_cast<size_t>(48), "three periods were captured");
		bool period0 = true, period1 = true, period2 = true;
		for (size_t n = 0; n < 16; n++)
		{
			const float raw = quantized(codec, rig.host->outputSample(0, n));
			const float raw1 = quantized(codec, rig.host->outputSample(0, 16 + n));
			const float raw2 = quantized(codec, rig.host->outputSample(0, 32 + n));
			period0 = period0 && std::fabs(out[n] - raw * 0.5f) < 1e-6f;
			period1 = period1 && std::fabs(out[16 + n] - raw1) < 1e-6f;
			period2 = period2 && std::fabs(out[32 + n] - raw2 * 0.5f) < 1e-6f;
		}
		harness.expect(period0, "period 0 was processed");
		harness.expect(period1, "the late period passed through untouched");
		harness.expect(period2, "processing resumed after the late period");
		harness.expectEqual(rig.wrapper->stats().late[0], 1ull, "the late block was counted");
		harness.expectEqual(rig.wrapper->stats().blocks[1], 0ull, "the disabled input direction was never processed");

		std::vector<float> in = decode(codec, rig.host->inputRecord(0));
		bool inputRaw = true;
		for (size_t n = 0; n < in.size(); n++)
			inputRaw = inputRaw && std::fabs(in[n] - quantized(codec, FakeAsioDriver::generatorSample(config.seed, 0, n))) < 1e-6f;
		harness.expect(inputRaw, "a disabled input direction is copied byte for byte");
	}

	TEST_CASE(AsioTests, testGoneIsStickyUntilReopen)
	{
		FakeAsioConfig config;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.processor->script = {Outcome::Gone};
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(0, 1);
		w->init(nullptr);
		rig.host->createBuffers(w, 16);
		w->start();
		rig.control()->pump(3);
		harness.expectEqual(rig.processor->calls, 1u, "after Gone the processor is not called again");
		harness.expectEqual(w->stop(), ASE_OK, "stop after Gone");
		harness.expectEqual(w->start(), ASE_HWMalfunction, "start after Gone fails loudly without a reopen");
		char message[124] = {};
		w->getErrorMessage(message);
		harness.expect(std::strstr(message, "went away") != nullptr, std::string("the error names the lost host: ") + message);
		harness.expectEqual(w->disposeBuffers(), ASE_OK, "dispose after Gone");
		harness.expectEqual(rig.wrapper->stats().gone[0], 1ull, "the Gone block was counted");
		rig.processor->script.clear();
		harness.expectEqual(rig.host->createBuffers(w, 16), ASE_OK, "reopen after Gone");
		harness.expectEqual(w->start(), ASE_OK, "start after the reopen works again");
		w->stop();
		w->disposeBuffers();
	}

	// Audit #348 TD-73: a reopened fake driver starts like a fresh one. Its
	// input generator used to carry on from where the previous stream
	// stopped, so a test that reopened could not predict the input from
	// sample 0.
	TEST_CASE(AsioTests, testReopenedTargetRestartsItsInput)
	{
		FakeAsioConfig config;
		config.seed = 5;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(1, 1);
		harness.require(w->init(nullptr) == ASIOTrue, "init");
		harness.require(rig.host->createBuffers(w, 16) == ASE_OK, "first createBuffers");
		harness.require(w->start() == ASE_OK, "first start");
		rig.control()->pump(3);
		w->stop();
		w->disposeBuffers();
		rig.control()->clearRecords();

		harness.require(rig.host->createBuffers(w, 16) == ASE_OK, "createBuffers again");
		harness.require(w->start() == ASE_OK, "start again");
		rig.control()->pump(2);
		w->stop();
		w->disposeBuffers();

		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		std::vector<float> in = decode(codec, supplied(rig.control(), 0));
		harness.requireEqual(in.size(), static_cast<size_t>(2 * 16), "the reopened stream supplied two periods");
		bool fromZero = true;
		for (size_t n = 0; n < in.size(); n++)
			fromZero = fromZero && std::fabs(in[n] - quantized(codec, FakeAsioDriver::generatorSample(config.seed, 0, n))) < 1e-6f;
		harness.expect(fromZero, "after the reopen the input starts again at generator sample 0");
	}

	TEST_CASE(AsioTests, testOutputReadyPath)
	{
		FakeAsioConfig config;
		StreamOptions options;
		options.processInput = false;
		asiotest::HostStub::Options hostOptions;
		hostOptions.callOutputReady = true;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		rig.processor->gain = 0.5f;
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(0, 2);
		w->init(nullptr);
		rig.host->createBuffers(w, 32);
		w->start();
		rig.control()->pump(3);
		w->stop();
		w->disposeBuffers();

		harness.expectEqual(rig.counters().outputReadyCalls, 3ul, "outputReady was forwarded to the target every period");
		harness.expectEqual(rig.processor->calls, 3u, "output was committed exactly once per period");
		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		std::vector<float> out = decode(codec, captured(rig.control(), 1));
		harness.requireEqual(out.size(), static_cast<size_t>(96), "three periods captured through outputReady");
		bool processed = true;
		for (size_t n = 0; n < out.size(); n++)
			processed = processed && std::fabs(out[n] - quantized(codec, rig.host->outputSample(1, n)) * 0.5f) < 1e-6f;
		harness.expect(processed, "output committed at outputReady carries the processed audio");
	}

	TEST_CASE(AsioTests, testUnopenedChannelsSeeSilence)
	{
		FakeAsioConfig config;
		config.outputChannels = 4;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.processor->gain = 1.0f;
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannelList({}, {0, 2});
		w->init(nullptr);
		rig.host->createBuffers(w, 16);
		harness.expectEqual(rig.processor->openedWith.channels[0], 4u, "the processor sees all four physical outputs");
		harness.expectEqual(rig.counters().createBuffersCalls, 1ul, "the target's buffers were created once");
		w->start();
		rig.control()->pump(2);
		w->stop();
		w->disposeBuffers();

		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		std::vector<float> ch1 = decode(codec, captured(rig.control(), 1));
		std::vector<float> ch2 = decode(codec, captured(rig.control(), 2));
		harness.requireEqual(ch1.size(), static_cast<size_t>(32), "the unopened channel exists on the target");
		bool silent = true;
		for (float sample : ch1)
			silent = silent && sample == 0.0f;
		harness.expect(silent, "a channel the host did not open plays silence");
		bool live = false;
		for (float sample : ch2)
			live = live || sample != 0.0f;
		harness.expect(live, "a channel the host opened plays its signal");
	}

	TEST_CASE(AsioTests, testResetAndRateChangePropagate)
	{
		FakeAsioConfig config;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.processor->gain = 0.5f;
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(0, 1);
		w->init(nullptr);
		rig.host->createBuffers(w, 16);
		w->start();

		rig.control()->raiseResetRequest();
		harness.expectEqual(rig.host->resetRequests(), 1ul, "the target's reset request reaches the host");
		harness.expectEqual(rig.counters().lastResetRequestAnswer, 1L, "the host's answer travels back to the target");

		rig.control()->pump(1);
		rig.control()->raiseSampleRateChange(96000.0);
		harness.expectEqual(rig.host->rateChanges(), 1ul, "sampleRateDidChange reaches the host");
		harness.expectNear(rig.host->lastRateChange(), 96000.0, 0.0, "with the new rate");
		harness.expectEqual(rig.host->resetRequests(), 2ul, "the wrapper asks the host to reset after a rate change");
		rig.control()->pump(2);
		harness.expectEqual(rig.processor->calls, 1u, "blocks after the rate change are not processed");
		w->stop();
		w->disposeBuffers();
		harness.expectEqual(rig.wrapper->stats().staleBlocks, 2u, "stale blocks were counted");

		SampleCodec codec;
		eapo::asio::findSampleCodec(config.sampleType, codec);
		std::vector<float> out = decode(codec, captured(rig.control(), 0));
		harness.requireEqual(out.size(), static_cast<size_t>(48), "three periods captured");
		bool stalePassed = true;
		for (size_t n = 16; n < 48; n++)
			stalePassed = stalePassed && std::fabs(out[n] - quantized(codec, rig.host->outputSample(0, n))) < 1e-6f;
		harness.expect(stalePassed, "stale blocks pass through untouched");

		harness.expectEqual(rig.host->createBuffers(w, 16), ASE_OK, "the reopen after the rate change succeeds");
		harness.expectNear(rig.processor->openedWith.sampleRate, 96000.0, 0.0, "the reopen carries the new rate");
		w->disposeBuffers();
	}

	TEST_CASE(AsioTests, testMissingDriverBuffer)
	{
		ScriptedRig rig(manualRig, FakeAsioConfig(), StreamOptions(), asiotest::HostStub::Options());
		rig.host->openChannels(1, 1);
		harness.requireEqual(rig.wrapper->init(nullptr), ASIOTrue, "the driver initializes");
		rig.fake->setCreateBuffersHookForTesting([](ASIOCallbacks*, std::span<ASIOBufferInfo> buffers) {
			buffers.front().buffers[0] = nullptr;
		});
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_HWMalfunction, "reject a missing input buffer");
		rig.fake->setCreateBuffersHookForTesting([](ASIOCallbacks*, std::span<ASIOBufferInfo> buffers) {
			buffers.back().buffers[1] = nullptr;
		});
		harness.requireEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_HWMalfunction, "reject a missing second output buffer");
		harness.expectEqual(rig.counters().disposeBuffersCalls, 2ul, "dispose each incomplete buffer set");
		harness.expectEqual(rig.processor->opens, 0u, "never open the processor over missing buffers");
		rig.fake->setCreateBuffersHookForTesting(nullptr);
		harness.expectEqual(rig.host->createBuffers(rig.wrapper, 64), ASE_OK, "complete buffers can still open");
	}

	TEST_CASE(AsioTests, testRejectedFormatsAndOpenFailures)
	{
		{
			FakeAsioConfig config;
			config.sampleType = ASIOSTDSDInt8LSB1;
			StreamOptions options;
			ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
			AsioWrapper* w = rig.wrapper;
			rig.host->openChannels(1, 1);
			w->init(nullptr);
			harness.expectEqual(rig.host->createBuffers(w, 64), ASE_InvalidMode, "DSD is refused at createBuffers");
			harness.expectEqual(rig.counters().createBuffersCalls, 0ul, "the target never saw the DSD createBuffers");
			harness.expectEqual(rig.processor->opens, 0u, "the processor was never opened for DSD");
			char message[124] = {};
			w->getErrorMessage(message);
			harness.expect(std::strstr(message, "sample format") != nullptr, std::string("the error explains the format: ") + message);
			harness.expect(w->state() == AsioWrapper::State::Initialized, "the wrapper stays Initialized");
		}
		{
			FakeAsioConfig config;
			StreamOptions options;
			ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
			rig.processor->openStatus = OpenReport::Status::Unavailable;
			AsioWrapper* w = rig.wrapper;
			rig.host->openChannels(1, 1);
			w->init(nullptr);
			harness.expectEqual(rig.host->createBuffers(w, 64), ASE_HWMalfunction, "an unavailable engine host fails createBuffers loudly");
			harness.expectEqual(rig.counters().createBuffersCalls, 1ul, "the target's buffers were created");
			harness.expectEqual(rig.counters().disposeBuffersCalls, 1ul, "and disposed again on the failure");
			harness.expectEqual(rig.processor->closes, 1u, "a failed processor open is closed immediately after callbacks drain");
			char message[124] = {};
			w->getErrorMessage(message);
			harness.expect(std::string(message) == "scripted failure", std::string("the processor's message is reported: ") + message);
			harness.expect(w->state() == AsioWrapper::State::Initialized, "the wrapper stays Initialized");
			harness.expect(rig.host->infos()[0].buffers[0] == nullptr, "the host's buffer pointers are cleared");
			rig.processor->openStatus = OpenReport::Status::Rejected;
			harness.expectEqual(rig.host->createBuffers(w, 64), ASE_InvalidMode, "a rejected format answers ASE_InvalidMode");
			harness.expectEqual(rig.processor->closes, 2u, "a rejected processor open is closed too");
			rig.processor->openStatus = OpenReport::Status::Ok;
			FILE* logFile = nullptr;
			harness.require(tmpfile_s(&logFile) == 0 && logFile != nullptr, "processor-open exception log opens");
			Logging::useStream(logFile, false, true, false);
			rig.processor->throwOnOpen = true;
			harness.expectEqual(rig.host->createBuffers(w, 64), ASE_HWMalfunction, "an exception from processor open fails createBuffers loudly");
			harness.expectEqual(rig.processor->closes, 3u, "a throwing processor open is closed after unwinding");
			harness.expectEqual(rig.counters().disposeBuffersCalls, 3ul, "each attempted processor open disposes the target buffers");
			rig.processor->throwOnOpen = false;
			rig.processor->throwUnknownOnOpen = true;
			harness.expectEqual(rig.host->createBuffers(w, 64), ASE_HWMalfunction, "an unknown processor-open exception fails createBuffers loudly");
			harness.expectEqual(rig.processor->closes, 4u, "an unknown throwing processor open is closed after unwinding");
			harness.expectEqual(rig.counters().disposeBuffersCalls, 4ul, "the unknown exception also disposes target buffers");
			std::fflush(logFile);
			std::rewind(logFile);
			std::wstring log;
			wchar_t text[1024] = {};
			while (std::fgetws(text, 1024, logFile) != nullptr)
				log.append(text);
			Logging::useStream(stdout, true, true, false);
			std::fclose(logFile);
			harness.expect(log.find(L"stream processor open threw a C++ exception: scripted open exception") != std::wstring::npos,
				"the processor-open C++ exception log names the site and what()");
			harness.expect(log.find(L"stream processor open threw an exception of unknown type") != std::wstring::npos,
				"the unknown processor-open exception log names the site");
		}
		{
			FakeAsioConfig config;
			config.failInit = 1;
			StreamOptions options;
			ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
			AsioWrapper* w = rig.wrapper;
			harness.expectEqual(w->init(nullptr), ASIOFalse, "a target that fails init fails the wrapper's init");
			char message[124] = {};
			w->getErrorMessage(message);
			harness.expect(std::strstr(message, "FakeAsio") != nullptr, "the target's error message is passed on");
			harness.expect(w->state() == AsioWrapper::State::Loaded, "the wrapper stays Loaded");
		}
	}

	TEST_CASE(AsioTests, testLatenciesAddTheProcessorsShare)
	{
		FakeAsioConfig config;
		config.inputLatency = 10;
		config.outputLatency = 20;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.processor->extraLatency = 64;
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(1, 1);
		w->init(nullptr);
		long in = 0, out = 0;
		w->getLatencies(&in, &out);
		harness.expectEqual(in, 10L, "before buffers the input latency is the target's");
		harness.expectEqual(out, 20L, "before buffers the output latency is the target's");
		rig.host->createBuffers(w, 64);
		w->getLatencies(&in, &out);
		harness.expectEqual(in, 10L + 64L, "the disabled input direction adds nothing beyond the target's buffer");
		harness.expectEqual(out, 20L + 64L + 64L, "the processed output direction adds the processor's share");
		w->disposeBuffers();
	}

	// Audit #566 question 8: an application compensates recording by the
	// latencies the driver reports, so the fixed delay of the configuration
	// is part of them for each direction the engine processes, and only for
	// those.
	TEST_CASE(AsioTests, testLatenciesAddTheConfigurationDelayOfProcessedDirectionsOnly)
	{
		FakeAsioConfig config;
		config.inputLatency = 10;
		config.outputLatency = 20;
		StreamOptions options;
		options.processInput = false;
		ScriptedRig rig(manualRig, config, options, asiotest::HostStub::Options());
		rig.processor->extraLatency = 64;
		rig.processor->engineLatency[static_cast<unsigned>(Direction::Output)] = 37;
		rig.processor->engineLatency[static_cast<unsigned>(Direction::Input)] = 11;
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(1, 1);
		w->init(nullptr);
		harness.require(rig.host->createBuffers(w, 64) == ASE_OK, "createBuffers");
		long in = 0, out = 0;
		w->getLatencies(&in, &out);
		harness.expectEqual(out, 20L + 64L + 64L + 37L, "the processed output direction adds the configuration's 37 frames");
		harness.expectEqual(in, 10L + 64L, "the unprocessed input direction does not add its engine's figure");
		w->disposeBuffers();
	}

	// Audit #566 question 8: when the configuration's delay changes while the
	// stream runs, a host that supports kAsioLatenciesChanged is sent it once
	// per change; a host that does not is sent nothing and reads the new value
	// at its next getLatencies. Each of the three buffer-switch paths (direct,
	// direct with outputReady, converting) is checked.
	TEST_CASE(AsioTests, testConfigurationDelayChangesAreAnnouncedOncePerChange)
	{
		enum class Path {Direct, OutputReady, Converting};
		for (const bool supports : {true, false})
		for (const Path path : {Path::Direct, Path::OutputReady, Path::Converting})
		{
			const std::string label = std::string(supports ? "supporting host" : "host without the message")
				+ (path == Path::Direct ? ", direct" : path == Path::OutputReady ? ", outputReady" : ", converting");
			FakeAsioConfig config;
			config.outputLatency = 20;
			StreamOptions options;
			options.allowResampling = path == Path::Converting;
			asiotest::HostStub::Options hostOptions;
			hostOptions.supportsLatenciesChanged = supports;
			hostOptions.callOutputReady = path == Path::OutputReady;
			ScriptedRig rig(manualRig, config, options, hostOptions);
			AsioWrapper* w = rig.wrapper;
			rig.host->openChannels(1, 1);
			harness.require(w->init(nullptr) == ASIOTrue, label + ": init");
			if (path == Path::Converting)
				harness.require(w->setSampleRate(44100.0) == ASE_OK, label + ": the application picks a converted rate");
			harness.require(rig.host->createBuffers(w, 64) == ASE_OK, label + ": createBuffers");
			harness.require(w->start() == ASE_OK, label + ": start");
			rig.control()->pump(2);
			harness.expectEqual(rig.host->latencyChanges(), 0ul, label + ": an unchanged delay announces nothing");

			rig.processor->engineLatency[static_cast<unsigned>(Direction::Output)] = 48;
			rig.control()->pump(3);
			harness.expectEqual(rig.host->latencyChanges(), supports ? 1ul : 0ul,
				label + ": one change of the output delay is one message, however many periods follow");

			rig.processor->engineLatency[static_cast<unsigned>(Direction::Output)] = 96;
			rig.processor->engineLatency[static_cast<unsigned>(Direction::Input)] = 96;
			rig.control()->pump(1);
			harness.expectEqual(rig.host->latencyChanges(), supports ? 2ul : 0ul,
				label + ": both directions changing in one period is one message");
			if (path != Path::Converting)
			{
				long in = 0, out = 0;
				w->getLatencies(&in, &out);
				harness.expectEqual(out, 20L + 64L + 96L, label + ": getLatencies reports the new output delay");
				harness.expectEqual(in, 0L + 64L + 96L, label + ": and the new input delay");
			}
			w->stop();
			w->disposeBuffers();
		}
	}

	TEST_CASE(AsioTests, testHostWithoutTimeInfo)
	{
		FakeAsioConfig config;
		StreamOptions options;
		asiotest::HostStub::Options hostOptions;
		hostOptions.supportsTimeInfo = false;
		ScriptedRig rig(manualRig, config, options, hostOptions);
		AsioWrapper* w = rig.wrapper;
		rig.host->openChannels(1, 1);
		w->init(nullptr);
		rig.host->createBuffers(w, 32);
		harness.expectEqual(rig.counters().hostSupportsTimeInfo, 0L, "the target is told the host has no time info");
		w->start();
		rig.control()->pump(2);
		w->stop();
		w->disposeBuffers();
		harness.expectEqual(rig.host->switches(), 2ul, "switches reached the host");
		harness.expectEqual(rig.host->timeInfoSwitches(), 0ul, "through the plain callback");
		harness.expectEqual(rig.counters().timeInfoSwitches, 0ul, "and the target used the plain callback too");
	}

	// ---- registry record ----

	TEST_CASE(AsioTests, testSyncDeadline)
	{
		StreamFormat format;
		format.sampleRate = 48000.0;
		format.frames = 480;   // a 10 ms period
		StreamOptions options;
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, options), 2500u, "the default deadline is a quarter of the period");
		options.deadlinePercent = 50;
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, options), 5000u, "50 percent is half the period");
		options.deadlinePercent = 75;
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, options), 7500u, "75 percent is three quarters");
		options.deadlineUs = 333;
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, options), 333u, "an explicit budget wins over the share");
		options.deadlineUs = 0;
		format.sampleRate = 0.0;
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, options), 0u, "no rate: no deadline");
	}

	TEST_CASE(AsioTests, testReadingSyncDeadlinesLimitsTheWaitWithoutChangingTheRecord)
	{
		test::FakeRegistry registry;
		eapo::asio::WrapperRecord record;
		record.wrapperClsid = L"{11111111-2222-3333-4444-555555555555}";
		record.targetClsid = L"{AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE}";
		record.options.mode = Mode::Sync;
		eapo::asio::WrapperRecords::write(registry, record);
		const std::wstring key = eapo::asio::WrapperRecords::recordKey(record.wrapperClsid);
		StreamFormat format;
		format.sampleRate = 48000.0;
		format.frames = 480;
		auto readOptions = [&](unsigned percent, unsigned us) {
			registry.writeDWORDValue(key, L"DeadlinePercent", percent);
			registry.writeDWORDValue(key, L"DeadlineUs", us);
			eapo::asio::WrapperRecord loaded;
			harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, loaded), "the deadline record loads");
			return loaded.options;
		};
		const auto excessive = readOptions(400, 0);
		harness.expectEqual(excessive.deadlinePercent, 100u, "a registry percentage stops at 100");
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, excessive), 10000u, "400 percent waits one 10 ms period");
		harness.expectEqual(registry.readDWORDValue(key, L"DeadlinePercent"), 400ul, "reading preserves the stored percentage");
		harness.expectEqual(readOptions(75, 40000000).deadlineUs, 1000000u, "a registry deadline stops at one second");
		harness.expectEqual(registry.readDWORDValue(key, L"DeadlineUs"), 40000000ul, "reading preserves the stored microseconds");
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, readOptions(75, 0)), 7500u, "75 percent of 10 ms is 7500 us");
		harness.expectEqual(eapo::asio::syncDeadlineUs(format, readOptions(0, 0)), 2500u, "zero keeps the quarter-period default");

		StreamOptions options;
		harness.require(eapo::asio::WrapperRecords::parseEntryOptionText(options, L"deadlinepercent", L"400"), "the text option loads");
		harness.expectEqual(options.deadlinePercent, 100u, "a text percentage stops at 100 too");
	}

	TEST_CASE(AsioTests, testWrapperRecordRoundTrip)
	{
		test::FakeRegistry registry;
		eapo::asio::WrapperRecord record;
		record.wrapperClsid = L"{11111111-2222-3333-4444-555555555555}";
		record.targetClsid = L"{AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE}";
		record.targetName = L"Some USB ASIO";
		record.options.processInput = false;
		record.options.float64Samples = true;
		record.options.allowResampling = true;
		record.options.mode = Mode::Sync;
		record.options.deadlineUs = 333;
		record.options.readyTimeoutMs = 4444;
		record.options.lingerMs = 5555;
		record.options.deadlinePercent = 50;
		record.autoStart = true;
		record.register32 = true;

		eapo::asio::WrapperRecord missing;
		harness.expectFalse(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, missing), "no record before write");

		eapo::asio::WrapperRecords::write(registry, record);
		const std::wstring key = eapo::asio::WrapperRecords::recordKey(record.wrapperClsid);
		harness.expect(key == L"HKEY_LOCAL_MACHINE\\SOFTWARE\\EqualizerAPO\\ASIO\\{11111111-2222-3333-4444-555555555555}", "the record key spelling");
		harness.expect(registry.readValue(key, L"TargetClsid") == record.targetClsid, "TargetClsid is written");
		harness.expectEqual(registry.readDWORDValue(key, L"ProcessInput"), 0ul, "ProcessInput is written as a DWORD");
		harness.expectEqual(registry.readDWORDValue(key, L"Float64Samples"), 1ul, "Float64Samples is written as a DWORD");
		harness.expectEqual(registry.readDWORDValue(key, L"Mode"), 0ul, "Sync is Mode 0 (Pipelined, the default, is 1)");

		eapo::asio::WrapperRecord back;
		harness.require(eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, back), "the record reads back");
		harness.expect(back.targetClsid == record.targetClsid, "TargetClsid round-trips");
		harness.expect(back.targetName == record.targetName, "TargetName round-trips");
		harness.expectFalse(back.options.processInput, "ProcessInput round-trips");
		harness.expectTrue(back.options.processOutput, "ProcessOutput round-trips");
		harness.expectTrue(back.options.float64Samples, "Float64Samples round-trips");
		harness.expectTrue(back.options.allowResampling, "AllowResampling round-trips");
		harness.expect(back.options.mode == Mode::Sync, "Mode round-trips");
		harness.expectEqual(back.options.deadlineUs, 333u, "DeadlineUs round-trips");
		harness.expectEqual(back.options.readyTimeoutMs, 4444u, "ReadyTimeoutMs round-trips");
		harness.expectEqual(back.options.lingerMs, 5555u, "LingerMs round-trips");
		harness.expectEqual(back.options.deadlinePercent, 50u, "DeadlinePercent round-trips");
		harness.expectTrue(back.autoStart, "AutoStart round-trips");
		harness.expectTrue(back.register32, "Register32 round-trips");

		// A record written by an older build without the optional values still reads.
		const std::wstring sparseKey = eapo::asio::WrapperRecords::recordKey(L"{99999999-2222-3333-4444-555555555555}");
		registry.seedKey(sparseKey);
		registry.seedString(sparseKey, L"TargetClsid", L"{F}");
		eapo::asio::WrapperRecord sparse;
		harness.require(eapo::asio::WrapperRecords::read(registry, L"{99999999-2222-3333-4444-555555555555}", sparse), "a sparse record reads");
		harness.expectTrue(sparse.options.processInput, "missing values take the defaults");
		harness.expect(sparse.options.mode == Mode::Pipelined, "a record without Mode runs pipelined, the default");
		harness.expectEqual(sparse.options.readyTimeoutMs, StreamOptions().readyTimeoutMs, "including the ready timeout");
		harness.expectEqual(sparse.options.deadlinePercent, 0u, "DeadlinePercent 0 = the quarter default");
		harness.expectFalse(sparse.autoStart, "a record without AutoStart does not start the host at boot");
		harness.expectFalse(sparse.register32, "a record without Register32 serves 64-bit hosts only");
		harness.expectFalse(sparse.options.float64Samples, "a record without Float64Samples uses the target type");
		harness.expectFalse(sparse.options.allowResampling, "a record without AllowResampling does not resample");

		eapo::asio::EntryOptions entryOptions = eapo::asio::WrapperRecords::entryOptions(back);
		harness.expectTrue(entryOptions.float64Samples, "entryOptions carries Float64Samples from the record");
		harness.expectTrue(entryOptions.allowResampling, "entry options copy AllowResampling");
		entryOptions.allowResampling = false;
		entryOptions.float64Samples = false;
		eapo::asio::WrapperRecords::setEntryOptions(back, entryOptions);
		harness.expectFalse(back.options.float64Samples, "setEntryOptions carries Float64Samples to the record");
		harness.expectFalse(back.options.allowResampling, "entry options write AllowResampling");

		eapo::asio::WrapperRecords::remove(registry, record.wrapperClsid);
		harness.expectFalse(registry.keyExists(key), "remove deletes the record");
		eapo::asio::WrapperRecords::remove(registry, record.wrapperClsid);
		harness.expect(true, "removing a missing record is not an error");
	}

	// ---- loopback latency matching ----

	TEST_CASE(AsioTests, testLatencyMatchingAndSummary)
	{
		const std::vector<int64_t> emitted = {0, 5000000, 10000000};
		asiotest::LatencyMatch match = asiotest::matchClicks(emitted, {1200, 5001200, 10001200}, 5000000);
		harness.expectEqual(match.matched, static_cast<size_t>(3), "constant latency matches every click");
		harness.expectEqual(match.missing, static_cast<size_t>(0), "constant latency has no missing click");
		harness.expectEqual(match.latency100ns[1], static_cast<int64_t>(1200), "constant latency is retained per click");
		asiotest::LatencySummary summary = asiotest::summarize(emitted, match, 500.0);
		harness.expectNear(summary.meanUs, 120.0, 1e-9, "constant latency mean");
		harness.expectNear(summary.stdevUs, 0.0, 1e-9, "constant latency deviation");

		match = asiotest::matchClicks(emitted, {1200, 10001200}, 5000000);
		harness.expectEqual(match.matched, static_cast<size_t>(2), "onsets on either side of a gap still match");
		harness.expectEqual(match.missing, static_cast<size_t>(1), "one absent onset is missing");
		harness.expectEqual(match.latency100ns[1], static_cast<int64_t>(INT64_MIN), "the missing click carries the sentinel");

		match = asiotest::matchClicks({0}, {1000, 2000}, 5000000);
		harness.expectEqual(match.matched, static_cast<size_t>(1), "the first onset is consumed");
		harness.expectEqual(match.extra, static_cast<size_t>(1), "an unused onset is extra");

		const std::vector<int64_t> stepEmitted = {0, 5000000, 10000000, 15000000};
		match = asiotest::matchClicks(stepEmitted, {1000, 5001000, 10011000, 15011000}, 5000000);
		summary = asiotest::summarize(stepEmitted, match, 500.0);
		harness.expectEqual(summary.steps, static_cast<size_t>(1), "one middle latency jump is one step");
		harness.expectNear(summary.largestStepUs, 1000.0, 1e-9, "the largest step keeps its positive sign");

		constexpr int64_t halfMinute = 30LL * 10000000LL;
		const std::vector<int64_t> driftEmitted = {0, halfMinute, halfMinute * 2, halfMinute * 3};
		std::vector<int64_t> driftOnsets;
		for (size_t i = 0; i < driftEmitted.size(); i++)
			driftOnsets.push_back(driftEmitted[i] + 1000 + static_cast<int64_t>(i) * 600);
		match = asiotest::matchClicks(driftEmitted, driftOnsets, halfMinute);
		summary = asiotest::summarize(driftEmitted, match, 500.0);
		harness.expectNear(summary.slopeUsPerMinute, 120.0, 1e-9, "linear drift reports microseconds per minute");

		match = asiotest::matchClicks({}, {}, 5000000);
		summary = asiotest::summarize({}, match, 500.0);
		harness.expectEqual(summary.count, static_cast<size_t>(0), "empty latency input has an empty summary");
		harness.expectNear(summary.meanUs, 0.0, 0.0, "empty latency input keeps zero statistics");
	}

	// ---- in-process engine adapter ----

	TEST_CASE(AsioTests, testInProcProcessorRunsTheEngine)
	{
		test::TestDirectory directory(L"AsioTests");
		const std::wstring configPath = directory.trackFile(L"config.txt");
		{
			std::ofstream file(configPath);
			file << "Channel: R\nPreamp: -6.0206 dB\n";
		}

		FakeAsioConfig config;
		config.sampleType = ASIOSTFloat32LSB;
		StreamOptions options;
		options.configPath = configPath;
		options.processInput = false;
		{
			ScriptedRig rig(manualRig, config, options, {}, std::make_unique<eapo::asio::InProcProcessor>());
			AsioWrapper* w = rig.wrapper;
			FakeAsioDriver* fake = rig.fake;
			auto& host = *rig.host;
			host.openChannels(0, 2);
			harness.require(w->init(nullptr) == ASIOTrue, "init");
			harness.requireEqual(host.createBuffers(w, 64), ASE_OK, "createBuffers with the in-process engine");
			harness.requireEqual(w->start(), ASE_OK, "start");
			fake->pump(3);
			w->stop();
			w->disposeBuffers();

			SampleCodec codec;
			eapo::asio::findSampleCodec(ASIOSTFloat32LSB, codec);
			std::vector<float> left = decode(codec, captured(fake, 0));
			std::vector<float> right = decode(codec, captured(fake, 1));
			harness.requireEqual(left.size(), static_cast<size_t>(192), "three periods on L");
			bool leftUntouched = true, rightHalved = true, firstBlockHalved = true;
			for (size_t n = 0; n < 192; n++)
			{
				leftUntouched = leftUntouched && std::fabs(left[n] - host.outputSample(0, n)) < 1e-6f;
				const bool halved = std::fabs(right[n] - host.outputSample(1, n) * 0.5f) < 2e-4f;
				rightHalved = rightHalved && halved;
				if (n < 64)
					firstBlockHalved = firstBlockHalved && halved;
			}
			harness.expect(leftUntouched, "Channel: R leaves L alone (channel names come from the channel count)");
			harness.expect(rightHalved, "the -6 dB preamp halves R");
			harness.expect(firstBlockHalved, "the first block is already filtered: the config loaded inside createBuffers");
		}
		directory.removeAll();
	}

	// #696: "Copy: C=L" copied nothing on an interface with 20 outputs,
	// because its channels had no names but 1 to 20.
	TEST_CASE(AsioTests, testWideInterfaceTakesChannelNames)
	{
		for (const char* line : {"Copy: C=L LFE=R SL=L SR=R\n", "Copy: C=L LFE=R RL=L RR=R\n", "Copy: 3=1 4=2 5=1 6=2\n"})
		{
			test::TestDirectory directory(L"AsioTests");
			const std::wstring configPath = directory.trackFile(L"config.txt");
			{
				std::ofstream file(configPath);
				file << line;
			}
			StreamFormat format;
			format.sampleRate = 48000.0;
			format.frames = 64;
			format.channels[0] = 20;
			StreamOptions options;
			options.configPath = configPath;
			{
				eapo::asio::InProcProcessor processor;
				harness.require(processor.open(format, options).status == OpenReport::Status::Ok, "a 20-output stream opens");
				double** planes = processor.planes(Direction::Output);
				std::fill_n(planes[0], format.frames, 0.5);
				std::fill_n(planes[1], format.frames, 0.25);
				harness.require(processor.process(Direction::Output) == Outcome::Processed, "the block is processed");
				for (unsigned channel = 0; channel < 20; channel++)
				{
					const double expected = channel >= 6 ? 0.0 : (channel % 2 == 0 ? 0.5 : 0.25);
					harness.expectNear(planes[channel][format.frames - 1], expected, 1e-12,
						std::string(line) + "output " + std::to_string(channel + 1));
				}
			}
			directory.removeAll();
		}
	}

	TEST_CASE(AsioTests, testAllInstancesReleased)
	{
		harness.expectEqual(AsioWrapper::instanceCount(), 0L, "every wrapper was released");
		harness.expectEqual(FakeAsioDriver::instanceCount(), 0L, "every fake driver was released");
	}
}

int main(int argc, char** argv)
{
	if (argc >= 3 && std::strcmp(argv[1], "--test-low-pipe") == 0)
	{
		const bool denyQuery = argc == 4 && std::strcmp(argv[3], "--deny-query") == 0;
		std::_Exit(test::runLowIntegrityPipeChild(argv[2], denyQuery)); // Only the parent runs the suites checked at exit.
	}
	// The engines built here must not manage this machine's power plan or bind
	// threads (docs/EnvironmentVariables.md).
#ifdef _WIN32
	SetEnvironmentVariableW(L"EAPO_XT_TEST_NO_CPU_OPTIONS", L"1");
#endif
	Logging::set(stderr, false, false, false);
	try
	{
		return test::runAll("AsioTests", {
			"StreamRingTests",
			"RateConverterTests",
			"RatePlanTests",
			"RateBridgeTests",
			"ResamplingTests",
			"DaemonTests",
			"DeviceRecordTests",
			"ClockPairTests",
			"DriftFollowerTests",
			"DriftResamplerTests",
			"ReceiverKeepaliveTests",
			"TailKeepaliveTests",
			"AppSessionsTests",
			"PrecisionTests",
			"AsioTests",
		});
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr, "AsioTests: unhandled exception: %s\n", error.what());
	}
	catch (...)
	{
		std::fprintf(stderr, "AsioTests: unhandled non-standard exception\n");
	}
	return 1;
}
