/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

#include "asio/AsioWrapper.h"
#include "asio/DaemonProcessor.h"
#include "asio/InProcProcessor.h"
#include "asio/ThreadHostLink.h"
#include "Tests/AsioSupport/HostStub.h"
#include "Tests/AsioTests/FakeEndpointClient.h"
#include "Tests/FakeAsioDriver/FakeAsio.h"
#include "Tests/TestDirectory.h"
#include "../TestHarness.h"

namespace
{
	using namespace eapo::asio;
	test::HarnessAccess harness;
	constexpr GUID wrapperId = {0xc0ffee09, 0x1111, 0x4222, {0x83,0x33,0x44,0x44,0x55,0x55,0x66,0x66}};
	constexpr double pi = 3.14159265358979323846;

	struct Rig
	{
		FakeAsioDriver* fake;
		AsioWrapper* wrapper;
		asiotest::HostStub host;
		Rig(FakeAsioConfig config, StreamOptions options, asiotest::HostStub::Options hostOptions,
			std::unique_ptr<IStreamProcessor> processor = std::make_unique<PassthroughProcessor>())
			: fake(new FakeAsioDriver()), wrapper(nullptr), host(hostOptions)
		{
			fake->configure(&config);
			wrapper = new AsioWrapper(fake, wrapperId, CLSID_FakeAsioText, options, std::move(processor));
			fake->Release();
			host.openChannels(config.inputChannels, config.outputChannels);
			harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "fake wrapper initializes");
		}
		~Rig()
		{
			if (wrapper->state() == AsioWrapper::State::Running)
				wrapper->stop();
			if (wrapper->state() == AsioWrapper::State::Prepared)
				wrapper->disposeBuffers();
			wrapper->Release();
		}
		Rig(const Rig&) = delete;
		Rig& operator=(const Rig&) = delete;
		void open(long frames, double rate = 44100)
		{
			harness.requireEqual(wrapper->setSampleRate(rate), ASE_OK, "application selects its rate");
			harness.requireEqual(host.createBuffers(wrapper, frames), ASE_OK, "buffers open");
			harness.requireEqual(wrapper->start(), ASE_OK, "stream starts");
		}
	};

	FakeAsioConfig configFor(double rate = 48000)
	{
		FakeAsioConfig config;
		config.sampleRate = rate;
		config.maxSize = 16384;
		config.inputChannels = 1;
		config.outputChannels = 1;
		return config;
	}

	StreamOptions heldOptions(double rate = 48000)
	{
		StreamOptions options;
		options.deviceSampleRate = rate;
		options.mode = Mode::Sync;
		return options;
	}

	std::vector<double> decode(const unsigned char* bytes, size_t size, long type = ASIOSTInt32LSB)
	{
		SampleCodec codec;
		findSampleCodec(type, codec);
		std::vector<double> result(size / codec.bytesPerSample);
		codec.toDouble(bytes, result.data(), static_cast<unsigned>(result.size()));
		return result;
	}

	std::vector<double> captured(Rig& rig, bool input = false)
	{
		const unsigned char* bytes = nullptr;
		unsigned long size = 0;
		if (input)
			rig.fake->suppliedInput(0, &bytes, &size);
		else
			rig.fake->capturedOutput(0, &bytes, &size);
		return decode(bytes, size);
	}

	size_t peak(const std::vector<double>& signal)
	{
		size_t result = 0;
		for (size_t frame = 1; frame < signal.size(); frame++)
		{
			if (std::abs(signal[frame]) > std::abs(signal[result]))
				result = frame;
		}
		return result;
	}

	void checkTone(const std::vector<double>& signal, double expectedGain)
	{
		const size_t first = 4800;
		harness.require(signal.size() >= 96000, "at least two seconds reach the device");
		double ss = 0.0, cc = 0.0, sc = 0.0, ys = 0.0, yc = 0.0;
		for (size_t frame = first; frame < signal.size(); frame++)
		{
			const double angle = 2.0 * pi * 1000.0 * static_cast<double>(frame) / 48000.0;
			const double sine = std::sin(angle), cosine = std::cos(angle);
			ss += sine * sine;
			cc += cosine * cosine;
			sc += sine * cosine;
			ys += signal[frame] * sine;
			yc += signal[frame] * cosine;
		}
		const double determinant = ss * cc - sc * sc;
		if (determinant <= 0.0 || signal.size() <= first)
		{
			harness.expect(false, "tone fit has a nondegenerate measurement interval");
			return;
		}
		const double a = (ys * cc - yc * sc) / determinant;
		const double b = (yc * ss - ys * sc) / determinant;
		double residual = 0.0;
		for (size_t frame = first; frame < signal.size(); frame++)
		{
			const double angle = 2.0 * pi * 1000.0 * static_cast<double>(frame) / 48000.0;
			const double error = signal[frame] - a * std::sin(angle) - b * std::cos(angle);
			residual += error * error;
		}
		// The host stub generates float samples, and the target quantizes to
		// signed 32-bit PCM. This permits both roundings, not a frequency error.
		harness.expectNear(std::hypot(a, b), 0.25 * expectedGain, 2e-7, "1 kHz retains its level through conversion and processing");
		harness.expect(std::sqrt(residual / static_cast<double>(signal.size() - first)) < 2e-7,
			"device signal fits 1 kHz within host-float and PCM rounding");
	}

	class ObservedLink final : public IHostLink
	{
	public:
		std::unique_ptr<eapo::ipc::RingProducer> open(const StreamFormat& format, const StreamOptions& options, OpenReport& report) override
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
		ThreadHostLink link_;
	};

	template<typename Position>
	uint64_t joined(const Position& value)
	{
		return (static_cast<uint64_t>(value.hi) << 32) | value.lo;
	}

	struct ClockCheck
	{
		AsioWrapper* wrapper = nullptr;
		uint64_t calls = 0;
		uint64_t previousTime = 0;
		long frames = 0;
		bool correct = true;
		IASIO* device = nullptr;      // the target, to read its own clock in the callback
	};
	ClockCheck clockCheck;

	void inspectClock(asiotest::HostStub& host, long index)
	{
		ASIOSamples position = {};
		ASIOTimeStamp time = {};
		clockCheck.correct = clockCheck.correct && clockCheck.wrapper->getSamplePosition(&position, &time) == ASE_OK;
		const ASIOTime& forwarded = host.lastTimeInfo();
		const uint64_t expectedPosition = clockCheck.calls * static_cast<uint64_t>(clockCheck.frames);
		clockCheck.correct = clockCheck.correct && joined(position) == expectedPosition
			&& joined(forwarded.timeInfo.samplePosition) == expectedPosition && index == static_cast<long>(clockCheck.calls & 1u)
			&& std::abs(static_cast<double>(joined(time)) - static_cast<double>(joined(forwarded.timeInfo.systemTime))) < 2.0
			&& forwarded.timeInfo.sampleRate == 44100 && forwarded.timeCode.flags == 0;
		if (clockCheck.calls == 0 && clockCheck.device != nullptr)
		{
			// The first call of a run plays the run's first device block: its
			// time stamp is the device's own for that block, whatever position
			// the device carried over from an earlier run.
			ASIOSamples devicePosition = {};
			ASIOTimeStamp deviceTime = {};
			clockCheck.correct = clockCheck.correct
				&& clockCheck.device->getSamplePosition(&devicePosition, &deviceTime) == ASE_OK
				&& std::abs(static_cast<double>(joined(time)) - static_cast<double>(joined(deviceTime))) < 2.0;
		}
		if (clockCheck.calls > 0)
		{
			const double interval = static_cast<double>(joined(time)) - static_cast<double>(clockCheck.previousTime);
			clockCheck.correct = clockCheck.correct && std::abs(interval - clockCheck.frames * 1e9 / 44100.0) <= 1001.0;
		}
		clockCheck.previousTime = joined(time);
		clockCheck.calls++;
	}

	uint64_t impulsePosition = 0;
	long impulseFrames = 0;
	void outputImpulse(asiotest::HostStub& host, long index)
	{
		for (const ASIOBufferInfo& info : host.infos())
		{
			if (info.isInput == ASIOFalse)
			{
				auto* samples = static_cast<int32_t*>(info.buffers[index]);
				for (long frame = 0; frame < impulseFrames; frame++)
					samples[frame] = impulsePosition + static_cast<uint64_t>(frame) == 10000 ? 1073741824 : 0;
			}
		}
		impulsePosition += static_cast<uint64_t>(impulseFrames);
	}
}

TEST_CASE(ResamplingTests, testHeldNegotiationAndInputReference)
{
	Rig rig(configFor(44100), heldOptions(), {});
	double rate = 0.0;
	rig.fake->getSampleRate(&rate);
	harness.expectEqual(rate, 44100.0, "init leaves the device clock alone");
	harness.expectEqual(rig.wrapper->canSampleRate(44100), ASE_OK, "converted rate is accepted");
	harness.expectEqual(rig.wrapper->canSampleRate(48001), ASE_NoClock, "unsupported conversion is refused");
	rig.open(64);
	rig.wrapper->getSampleRate(&rate);
	harness.expectEqual(rate, 44100.0, "application sees its selected rate");
	rig.fake->getSampleRate(&rate);
	harness.expectEqual(rate, 48000.0, "target stays at held rate");
	harness.expectEqual(rig.wrapper->format().sampleRate, 48000.0, "engine format is device rate");
	harness.expectEqual(rig.wrapper->format().frames, 64u, "engine format is device frames");
	harness.expectEqual(rig.host.rateChanges(), 0ul, "device hold is not reported as an application rate change");
	rig.fake->pump(300);
	rig.wrapper->stop();
	const std::vector<double> supplied = captured(rig, true);
	RateConverter converter;
	converter.prepare(1, 48000, 44100, static_cast<uint32_t>(supplied.size()));
	std::vector<double> reference(converter.outputFramesFor(static_cast<uint32_t>(supplied.size())));
	const double* source[] = {supplied.data()};
	double* destination[] = {reference.data()};
	converter.process(source, static_cast<uint32_t>(supplied.size()), destination);
	const auto& bytes = rig.host.inputRecord(0);
	const std::vector<double> received = decode(bytes.data(), bytes.size());
	bool exact = received.size() > 66;
	for (size_t frame = 0; frame < received.size(); frame++)
	{
		const double expected = frame < 66 ? 0.0 : reference[frame - 66];
		exact = exact && std::abs(received[frame] - expected) < 1e-9;
	}
	harness.expect(exact, "input matches an independent converter with 66 initial silent frames");
}

TEST_CASE(ResamplingTests, testTonePassthroughEngineAndDaemonModes)
{
	test::TestDirectory directory(L"ResamplingTests");
	const std::wstring path = directory.trackFile(L"config.txt");
	{
		std::ofstream config(path);
		config << "Preamp: -6 dB\n";
	}
	for (unsigned adapter = 0; adapter < 4; adapter++)
	{
		StreamOptions options = heldOptions();
		options.configPath = path;
		options.deadlineUs = 250000;
		options.mode = adapter == 3 ? Mode::Pipelined : Mode::Sync;
		ObservedLink* observed = nullptr;
		std::unique_ptr<IStreamProcessor> processor;
		if (adapter == 0)
			processor = std::make_unique<PassthroughProcessor>();
		else if (adapter == 1)
			processor = std::make_unique<InProcProcessor>();
		else
		{
			auto link = std::make_unique<ObservedLink>();
			observed = link.get();
			processor = std::make_unique<DaemonProcessor>(std::move(link));
		}
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleRate = 44100;
		hostOptions.sineHz = 1000;
		hostOptions.outputScale = 0.25f;
		hostOptions.callOutputReady = adapter % 2 == 1;
		Rig rig(configFor(), options, hostOptions, std::move(processor));
		rig.open(512);
		for (uint32_t sequence = 1; sequence <= 200; sequence++)
		{
			rig.fake->pump(1);
			if (observed != nullptr)
			{
				const ULONGLONG deadline = GetTickCount64() + 10000;
				while ((!observed->observed->completed(Direction::Output, sequence) || !observed->observed->completed(Direction::Input, sequence))
					&& GetTickCount64() < deadline)
					Sleep(1);
				harness.require(observed->observed->completed(Direction::Output, sequence), "daemon completed before the next fake device period");
			}
		}
		rig.wrapper->stop();
		checkTone(captured(rig), adapter == 0 ? 1.0 : std::pow(10.0, -6.0 / 20.0));
		harness.expectEqual(rig.wrapper->stats().late[0] + rig.wrapper->stats().late[1], uint64_t(0), "no processor block is late");
		long inputLatency = 0, outputLatency = 0;
		rig.wrapper->getLatencies(&inputLatency, &outputLatency);
		RateBridge bridge;
		bridge.prepare(44100, 48000, 512, 512, {true}, {true});
		const long targetShare = static_cast<long>(std::ceil((adapter == 3 ? 1024.0 : 512.0) * 44100.0 / 48000.0));
		harness.expectEqual(outputLatency, targetShare + static_cast<long>(bridge.outputLatencyFrames()), "daemon latency is converted from device frames");
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.outputReadyCalls, hostOptions.callOutputReady ? 201ul : 1ul, "outputReady is queried once and signalled only after complete device output");
	}
	directory.removeAll();
}

TEST_CASE(ResamplingTests, testApplicationClockAndRestart)
{
	for (const long keepPosition : {0L, 1L})
	for (const long frames : {64L,512L,-64L,-512L})
	{
		FakeAsioConfig config = configFor();
		// A target that carries its position on across stop/start (the WASAPI
		// exclusive target does) must not shift the restarted run's time stamps.
		config.keepPositionOnStart = keepPosition;
		const long appFrames = std::abs(frames);
		if (frames < 0)
		{
			config.granularity = 0;
			config.preferredSize = appFrames * 2;
		}
		Rig rig(config, heldOptions(), {});
		rig.open(appFrames);
		rig.host.onSwitch = &inspectClock;
		for (unsigned run = 0; run < 2; run++)
		{
			clockCheck = {rig.wrapper, 0, 0, appFrames, true, rig.fake};
			ASIOSamples position = {};
			ASIOTimeStamp stamp = {};
			rig.wrapper->getSamplePosition(&position, &stamp);
			harness.expectEqual(joined(position), uint64_t(0), "start resets application position");
			rig.fake->pump(300);
			harness.expect(clockCheck.correct && clockCheck.calls > 200, "all callback positions, timestamps and indices match the application clock");
			rig.wrapper->stop();
			if (run == 0)
				rig.wrapper->start();
		}
	}
}

TEST_CASE(ResamplingTests, testMeasuredLatencies)
{
	for (const long frames : {64L,512L,2048L})
	{
		FakeAsioConfig config = configFor();
		config.inputImpulseFrame = 10000;
		Rig rig(config, heldOptions(), {});
		rig.open(frames);
		impulsePosition = 0;
		impulseFrames = frames;
		rig.host.onSwitch = &outputImpulse;
		long inputLatency = 0, outputLatency = 0;
		rig.wrapper->getLatencies(&inputLatency, &outputLatency);
		const uint32_t deviceFrames = rig.wrapper->format().frames;
		rig.fake->pump(static_cast<long>(50000u / deviceFrames));
		rig.wrapper->stop();
		const auto& inputBytes = rig.host.inputRecord(0);
		const double measuredInput = static_cast<double>(peak(decode(inputBytes.data(), inputBytes.size()))) - 10000.0 * 44100.0 / 48000.0;
		const double measuredOutput = static_cast<double>(peak(captured(rig))) * 44100.0 / 48000.0 - 10000.0;
		harness.expect(measuredInput <= inputLatency && measuredOutput <= outputLatency, "reported latencies never understate the measured impulse delay");
		// The fake records at the callback and reports one device buffer of its
		// own latency, which the impulse does not see. Less that share, the
		// figures match the measurement to the frame it is read on.
		const long targetShare = static_cast<long>(std::ceil(deviceFrames * 44100.0 / 48000.0));
		harness.expect(inputLatency - targetShare - measuredInput <= 2.0
			&& outputLatency - targetShare - measuredOutput <= 2.0,
			"reported latencies do not overstate the measured impulse delay");
		std::printf("Resampling 44100/48000 app=%ld device=%u: reported input=%ld (%.6f ms) output=%ld (%.6f ms); measured input=%.6f (%.6f ms) output=%.6f (%.6f ms)\n",
			frames, deviceFrames, inputLatency, inputLatency * 1000.0 / 44100, outputLatency, outputLatency * 1000.0 / 44100,
			measuredInput, measuredInput * 1000.0 / 44100, measuredOutput, measuredOutput * 1000.0 / 44100);
	}
}

TEST_CASE(ResamplingTests, testEqualRatesAndRefusedHold)
{
	std::vector<double> ordinary;
	for (unsigned run = 0; run < 3; run++)
	{
		FakeAsioConfig config = configFor();
		StreamOptions options;
		options.deviceSampleRate = run == 0 ? 0 : (run == 1 ? 48000 : 192000);
		Rig rig(config, options, {});
		if (run == 2)
			harness.expectEqual(rig.wrapper->canSampleRate(192000), ASE_NoClock, "rejected hold falls back to the target's rate answers");
		rig.open(64, 48000);
		rig.fake->pump(40);
		rig.wrapper->stop();
		const auto result = captured(rig);
		if (run == 0)
			ordinary = result;
		else
			harness.expect(result.size() == ordinary.size() && std::memcmp(result.data(), ordinary.data(), result.size() * sizeof(double)) == 0,
				"equal or refused hold leaves target PCM bit-identical");
	}
}

TEST_CASE(ResamplingTests, testRateChangesAndDeviceSizing)
{
	{
		Rig rig(configFor(), heldOptions(), {}, std::make_unique<PassthroughProcessor>());
		rig.open(64);
		rig.fake->pump(10);
		harness.expectEqual(rig.wrapper->setSampleRate(96000), ASE_OK, "live application rate changes are accepted for the next stream");
		harness.expectEqual(rig.host.lastRateChange(), 96000.0, "application sees its requested new rate");
		harness.expectEqual(rig.host.resetRequests(), 1ul, "application rate change requests reset");
		double rate = 0;
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, 44100.0, "existing buffers retain their original application rate until reopened");
		rig.fake->pump(10);
		rig.wrapper->disposeBuffers();
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_OK, "new rate stream reopens");
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, 96000.0, "reopened stream adopts new application rate");
		rig.wrapper->start();
		rig.fake->pump(10);
		const unsigned long changes = rig.host.rateChanges();
		rig.fake->raiseSampleRateChange(44100);
		harness.expectEqual(rig.host.rateChanges(), changes, "external device rate is not handed to the application");
		harness.expectEqual(rig.host.resetRequests(), 2ul, "external rate change requests reset");
		rig.wrapper->disposeBuffers();
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_OK, "external device change can be repaired");
		rig.fake->getSampleRate(&rate);
		harness.expectEqual(rate, 48000.0, "reopening restores held device rate");
	}
	for (const long frames : {64L,2048L})
	{
		Rig rig(configFor(192000), heldOptions(192000), {});
		rig.open(frames);
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.lastBufferSize, frames == 64 ? 256L : 8192L, "target receives nearest-ratio power-of-two buffer");
	}
}

TEST_CASE(ResamplingTests, testFakeEndpointEntry)
{
	wasapi::EndpointSetup setup;
	setup.client = std::make_unique<asiotest::FakeEndpointClient>(5);
	setup.friendlyName = L"Rate bridge test endpoint";
	setup.channels = 2;
	setup.channelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
	setup.sampleRate = 48000;
	setup.minPeriodHns = wasapi::hnsFromFrames(256, setup.sampleRate);
	setup.container = {ASIOSTFloat32LSB, 32, 32, true};
	auto* target = new WasapiExclusiveTarget(std::move(setup), {});
	auto* wrapper = new AsioWrapper(target, wrapperId, L"fake endpoint", heldOptions(), std::make_unique<PassthroughProcessor>());
	target->Release();
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleType = ASIOSTFloat32LSB;
	asiotest::HostStub host(hostOptions);
	host.openChannels(0, 2);
	harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "injected endpoint initializes without hardware");
	harness.requireEqual(wrapper->setSampleRate(44100), ASE_OK, "endpoint entry accepts converted application rate");
	harness.requireEqual(host.createBuffers(wrapper, 256), ASE_OK, "endpoint entry opens resampling buffers");
	harness.requireEqual(wrapper->start(), ASE_OK, "endpoint entry starts");
	const ULONGLONG deadline = GetTickCount64() + 5000;
	while (host.switches() < 12 && GetTickCount64() < deadline)
		Sleep(1);
	wrapper->stop();
	harness.expect(host.switches() >= 12, "fake endpoint drives application through rate bridge");
	harness.expectEqual(wrapper->format().sampleRate, 48000.0, "endpoint engine uses device rate");
	wrapper->disposeBuffers();
	wrapper->Release();
}

TEST_CASE(ResamplingTests, testOriginalAudioSurvivesProcessorOutcomesAndStaleFormat)
{
	class MutatingProcessor final : public IStreamProcessor
	{
	public:
		explicit MutatingProcessor(Outcome result) : result_(result) {}
		OpenReport open(const StreamFormat& format, const StreamOptions&) override
		{
			for (unsigned slot = 0; slot < directionCount; slot++)
			{
				samples_[slot].assign(format.frames, 0.0);
				planes_[slot] = samples_[slot].data();
			}
			OpenReport report;
			report.status = OpenReport::Status::Ok;
			return report;
		}
		double** planes(Direction direction) noexcept override {return &planes_[slotOf(direction)];}
		Outcome process(Direction direction) noexcept override
		{
			for (double& sample : samples_[slotOf(direction)])
				sample *= 0.25;
			return result_;
		}
		void close() noexcept override {}
	private:
		Outcome result_;
		std::vector<double> samples_[directionCount];
		double* planes_[directionCount] = {};
	};
	std::vector<double> original;
	{
		Rig rig(configFor(), heldOptions(), {});
		rig.open(64);
		rig.fake->pump(60);
		rig.wrapper->stop();
		original = captured(rig);
	}
	for (const Outcome outcome : {Outcome::Off, Outcome::LateDropped, Outcome::Gone, Outcome::Processed})
	{
		Rig rig(configFor(), heldOptions(), {}, std::make_unique<MutatingProcessor>(outcome));
		rig.open(64);
		rig.fake->pump(30);
		if (outcome == Outcome::Processed)
			rig.wrapper->setSampleRate(96000);
		rig.fake->pump(30);
		rig.wrapper->stop();
		const auto result = captured(rig);
		harness.requireEqual(result.size(), original.size(), "fallback preserves output frame count");
		bool correct = true;
		for (size_t frame = 0; frame < result.size(); frame++)
		{
			const double expected = outcome == Outcome::Processed && frame < 30u * 64u ? original[frame] * 0.25 : original[frame];
			correct = correct && std::abs(result[frame] - expected) <= 1e-9;
		}
		harness.expect(correct, "no-audio outcomes and stale buffers use the unmodified converted originals");
		if (outcome == Outcome::Processed)
			harness.expectEqual(rig.wrapper->stats().staleBlocks, 60u, "both stale directions bypass processing");
	}
}

TEST_CASE(ResamplingTests, testPreferredAndSteppedSizesAndRejectedRate)
{
	for (const long granularity : {0L,24L})
	{
		FakeAsioConfig config = configFor();
		config.minSize = 40;
		config.maxSize = 400;
		config.preferredSize = 192;
		config.granularity = granularity;
		Rig rig(config, heldOptions(), {});
		rig.open(64);
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.lastBufferSize, granularity == 0 ? 192L : 64L, "fixed and arithmetic-progression sizes follow the target's rules");
	}
	FakeAsioConfig config = configFor(44100);
	config.refusedRate = 48000;
	Rig rig(config, heldOptions(), {});
	harness.expectEqual(rig.wrapper->canSampleRate(48000), ASE_NoClock, "explicit target rejection is forwarded");
	harness.expectEqual(rig.wrapper->setSampleRate(48000), ASE_NoClock, "explicit rejected set is forwarded");
	rig.open(64);
	double rate = 0;
	rig.wrapper->getSampleRate(&rate);
	harness.expectEqual(rate, 44100.0, "rejected hold forwards current sample rate");
	rig.fake->pump(20);
	harness.expectEqual(rig.host.switches(), 20ul, "rejected hold does not alter callback scheduling");
}

TEST_CASE(ResamplingTests, testGeometricBufferSizeTieChoosesSmaller)
{
	FakeAsioConfig config = configFor(40500);
	config.minSize = 36;
	config.maxSize = 81;
	config.granularity = 45;
	Rig rig(config, heldOptions(40500), {});
	rig.open(64, 48000);
	FakeAsioCounters counters;
	rig.fake->counters(&counters);
	harness.expectEqual(counters.lastBufferSize, 36L, "36 and 81 are equally far by ratio from 54; choose 36");
}
