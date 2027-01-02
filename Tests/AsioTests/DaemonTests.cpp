/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The daemon adapter over the thread host: the same DaemonProcessor,
	StreamRing and EngineHostCore the shipped wrapper and host run, with the
	host on a thread in this process. Pins that the adapter hashes exactly
	like the in-process one (transparency), the pipelined shape (one silent
	block, then everything one period late, latency reported), what a late
	pipelined block puts out, a host that dies mid-stream (Gone, sticky, and
	a clean reopen), the facts the serving loop publishes, and the loud
	failure when the real host executable is missing.
*/

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <malloc.h>

#include "asio/AsioWrapper.h"
#include "asio/DaemonProcessor.h"
#include "asio/EngineHostCore.h"
#include "asio/HostControlServer.h"
#include "asio/HostLaunch.h"
#include "asio/HostProtocol.h"
#include "asio/InProcProcessor.h"
#include "asio/SampleCodec.h"
#include "asio/StreamFacts.h"
#include "asio/StreamHost.h"
#include "asio/ThreadHostLink.h"
#include "asio/Win32HostLink.h"
#include "devices/AsioAPOInfo.h"
#include "services/logging/Logging.h"
#include "Tests/AsioSupport/HostStub.h"
#include "Tests/AsioSupport/Rig.h"
#include "Tests/FakeAsioDriver/FakeAsio.h"
#include "Tests/FakeRegistry.h"
#include "Tests/LowIntegrityPipeClient.h"
#include "Tests/TestDirectory.h"
#include "../TestHarness.h"

namespace eapo::asio
{
	struct DaemonProcessorTestAccess
	{
		static void seedSequence(DaemonProcessor& processor, Direction direction, uint32_t sequence) noexcept
		{
			DaemonProcessor::Lane& lane = processor.lanes_[slotOf(direction)];
			lane.sequence = sequence;
			lane.preparedSequence = sequence;
			lane.publishable = false;
			lane.prepared = false;
		}

		static bool waitUntilCompleted(DaemonProcessor& processor, Direction direction, uint32_t sequence,
			DWORD timeoutMs) noexcept
		{
			const ULONGLONG deadline = GetTickCount64() + timeoutMs;
			for (;;)
			{
				if (processor.producer_ != nullptr && processor.producer_->completed(direction, sequence))
					return true;
				if (GetTickCount64() >= deadline)
					return false;
				Sleep(1);
			}
		}
	};
}

using eapo::asio::AsioWrapper;
using eapo::asio::DaemonProcessor;
using eapo::asio::Direction;
using eapo::asio::IHostLink;
using eapo::asio::IStreamProcessor;
using eapo::asio::Mode;
using eapo::asio::OpenReport;
using eapo::asio::Outcome;
using eapo::asio::SampleCodec;
using eapo::asio::StreamFormat;
using eapo::asio::StreamOptions;
using eapo::asio::ThreadHostLink;

namespace
{
	test::HarnessAccess harness;

	constexpr GUID testWrapperClsid = {0xc0ffee01, 0x1111, 0x4222, {0x83, 0x33, 0x44, 0x44, 0x55, 0x55, 0x66, 0x66}};
	constexpr asiotest::RigOptions daemonRig = {
		.entry = testWrapperClsid, .host = asiotest::HostLifetime::CallerOwned, .matchSampleType = false,
		.openChannels = false, .initialize = false, .stopAndDispose = false
	};
	constexpr DWORD completionTimeoutMs = 10000;

	struct Capture
	{
		std::vector<std::vector<unsigned char>> outputs;
		std::vector<std::vector<unsigned char>> inputs;
		long inputLatency = 0;
		long outputLatency = 0;
		eapo::asio::StreamStats stats;
		uint32_t completionTimeoutSequence = 0;
		bool started = false;
	};

	struct SeededRingState
	{
		std::vector<unsigned char> storage;
		eapo::ipc::RingHeader* header = nullptr;
	};

	class SeededHostLink final : public IHostLink
	{
	public:
		explicit SeededHostLink(std::shared_ptr<SeededRingState> state)
			: state_(std::move(state))
		{
		}

		std::unique_ptr<eapo::ipc::RingProducer> open(const StreamFormat& format, const StreamOptions&, OpenReport& report) override
		{
			state_->storage.assign(eapo::ipc::RingGeometry::totalBytes(format) + eapo::ipc::ringAlignment, 0);
			uintptr_t address = reinterpret_cast<uintptr_t>(state_->storage.data());
			address = (address + eapo::ipc::ringAlignment - 1) & ~static_cast<uintptr_t>(eapo::ipc::ringAlignment - 1);
			state_->header = reinterpret_cast<eapo::ipc::RingHeader*>(address);
			eapo::ipc::RingSync sync;
			auto producer = std::make_unique<eapo::ipc::RingProducer>(state_->header, format, GetCurrentProcessId(), sync);
			WriteRelease(&state_->header->state, static_cast<LONG>(eapo::ipc::RingState::Ready));
			report.status = OpenReport::Status::Ok;
			return producer;
		}

		void close(std::unique_ptr<eapo::ipc::RingProducer> producer) noexcept override
		{
			if (producer != nullptr)
				producer->close();
			producer.reset();
			state_->header = nullptr;
		}

	private:
		std::shared_ptr<SeededRingState> state_;
	};

	// Runs one stream over `processor` and returns what reached the fake's
	// outputs and the host's inputs. When outputCompletion is present, each
	// period waits for its output sequence to complete before pumping the next.
	Capture runStream(std::unique_ptr<IStreamProcessor> processor, const StreamOptions& options, long frames, long periods,
		long inputs, long outputs, AsioWrapper** keep = nullptr, FakeAsioDriver** keepFake = nullptr,
		DaemonProcessor* outputCompletion = nullptr)
	{
		Capture capture;
		FakeAsioConfig config;
		config.sampleType = ASIOSTInt32LSB;
		config.inputChannels = inputs;
		config.outputChannels = outputs;
		asiotest::Rig<> rig(daemonRig, config, options, {}, std::move(processor));
		FakeAsioDriver* fake = rig.fake;
		AsioWrapper* wrapper = rig.wrapper;
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTInt32LSB;
		{
			asiotest::HostStub host(hostOptions);
			host.openChannels(inputs, outputs);
			wrapper->init(nullptr);
			if (host.createBuffers(wrapper, frames) == ASE_OK)
			{
				wrapper->getLatencies(&capture.inputLatency, &capture.outputLatency);
				if (wrapper->start() == ASE_OK)
				{
					capture.started = true;
					if (outputCompletion == nullptr)
						fake->pump(periods);
					for (uint32_t sequence = 1; outputCompletion != nullptr && sequence <= static_cast<uint32_t>(periods); sequence++)
					{
						fake->pump(1);
						if (!eapo::asio::DaemonProcessorTestAccess::waitUntilCompleted(
							*outputCompletion, Direction::Output, sequence, completionTimeoutMs))
						{
							capture.completionTimeoutSequence = sequence;
							break;
						}
					}
					wrapper->stop();
				}
				capture.stats = wrapper->stats();
				wrapper->disposeBuffers();
			}
			for (long c = 0; c < outputs; c++)
			{
				const unsigned char* data = nullptr;
				unsigned long bytes = 0;
				fake->capturedOutput(c, &data, &bytes);
				capture.outputs.emplace_back(data, data + bytes);
			}
			for (long c = 0; c < inputs; c++)
				capture.inputs.push_back(host.inputRecord(static_cast<size_t>(c)));
		}
		if (keep != nullptr)
		{
			wrapper->AddRef();
			*keep = wrapper;
			*keepFake = fake;
		}
		return capture;
	}

	std::wstring writeConfig(test::TestDirectory& directory, const char* text)
	{
		const std::wstring path = directory.trackFile(L"config.txt");
		std::ofstream file(path);
		file << text;
		return path;
	}

	TEST_CASE(DaemonTests, testDaemonMatchesInProc)
	{
		test::TestDirectory directory(L"DaemonTests");
		const std::wstring configPath = writeConfig(directory,
			"Preamp: -6.0206 dB\nFilter: ON PK Fc 1000 Hz Gain -3 dB Q 1.0\nChannel: R\nDelay: 3 samples\n");
		StreamOptions options;
		options.configPath = configPath;
		options.readyTimeoutMs = 20000;
		options.mode = Mode::Sync;
		// This test compares bytes, not timing: the automatic deadline (a
		// quarter period) is what the probe gate measures, and a loaded box
		// misses it through the plain thread host.
		options.deadlineUs = 20000000;

		Capture inproc = runStream(std::make_unique<eapo::asio::InProcProcessor>(), options, 64, 40, 2, 2);
		Capture daemon = runStream(std::make_unique<DaemonProcessor>(std::make_unique<ThreadHostLink>()), options, 64, 40, 2, 2);
		harness.require(inproc.started && daemon.started, "both streams started");
		harness.expect(daemon.outputs == inproc.outputs, "the daemon adapter's output is byte-identical to the in-process adapter's");
		harness.expect(daemon.inputs == inproc.inputs, "and so is the captured input");
		harness.expectEqual(daemon.outputLatency, inproc.outputLatency, "sync mode adds no latency");
		harness.expectEqual(daemon.stats.late[0] + daemon.stats.late[1], 0ull, "no block was late at a 20 s deadline");
		harness.expectEqual(daemon.stats.blocks[0], 40ull, "every output block went through the ring");
		directory.removeAll();
	}

	TEST_CASE(DaemonTests, testPipelinedShape)
	{
		test::TestDirectory directory(L"DaemonTests");
		const std::wstring configPath = writeConfig(directory, "Preamp: -6.0206 dB\n");
		StreamOptions options;
		options.configPath = configPath;
		options.processInput = false;
		options.mode = Mode::Sync;
		options.deadlineUs = 20000000;   // shape, not timing (see above)

		constexpr long frames = 256;
		Capture sync = runStream(std::make_unique<DaemonProcessor>(std::make_unique<ThreadHostLink>()), options, frames, 10, 0, 1);
		options.mode = Mode::Pipelined;
		auto pipelinedProcessor = std::make_unique<DaemonProcessor>(std::make_unique<ThreadHostLink>(true));
		DaemonProcessor* const observedPipelined = pipelinedProcessor.get();
		// This case checks shape, so each block completes before the next
		// buffer switch instead of relying on the host winning a timed race.
		Capture pipelined = runStream(std::move(pipelinedProcessor), options, frames, 10, 0, 1,
			nullptr, nullptr, observedPipelined);
		harness.require(sync.started && pipelined.started, "both streams started");
		harness.requireEqual(pipelined.completionTimeoutSequence, 0u,
			"the thread host completes every pipelined block before the next period");
		harness.expectEqual(pipelined.outputLatency, sync.outputLatency + frames, "pipelined mode reports one buffer more");

		SampleCodec codec;
		eapo::asio::findSampleCodec(ASIOSTInt32LSB, codec);
		std::vector<double> a(sync.outputs[0].size() / 4), b(pipelined.outputs[0].size() / 4);
		codec.toDouble(sync.outputs[0].data(), a.data(), static_cast<unsigned>(a.size()));
		codec.toDouble(pipelined.outputs[0].data(), b.data(), static_cast<unsigned>(b.size()));
		harness.requireEqual(b.size(), static_cast<size_t>(frames * 10), "ten periods captured");
		bool firstSilent = true, shifted = true;
		for (size_t n = 0; n < static_cast<size_t>(frames); n++)
			firstSilent = firstSilent && b[n] == 0.0f;
		for (size_t n = frames; n < b.size(); n++)
			shifted = shifted && std::fabs(b[n] - a[n - frames]) < 1e-7f;
		harness.expect(firstSilent, "the first pipelined block is silence");
		harness.expect(shifted, "every later block is the sync result one period late");
		directory.removeAll();
	}

	TEST_CASE(DaemonTests, testPipelinedWrapDoesNotInsertSecondSilentBlock)
	{
		auto state = std::make_shared<SeededRingState>();
		DaemonProcessor processor(std::make_unique<SeededHostLink>(state));
		StreamFormat format;
		format.sampleRate = 48000.0;
		format.frames = 4;
		format.channels[static_cast<unsigned>(Direction::Output)] = 1;
		StreamOptions options;
		options.mode = Mode::Pipelined;
		options.processInput = false;
		OpenReport report = processor.open(format, options);
		harness.require(report.status == OpenReport::Status::Ok, "the seeded pipelined processor opens");
		harness.require(state->header != nullptr, "the seeded host exposes its ring header");

		const auto fill = [&format](double* samples, double value) {
			for (uint32_t frame = 0; frame < format.frames; frame++)
				samples[frame] = value;
		};
		const auto planeIs = [&format](const double* samples, double value) {
			for (uint32_t frame = 0; frame < format.frames; frame++)
			{
				if (samples[frame] != value)
					return false;
			}
			return true;
		};

		double** planes = processor.planes(Direction::Output);
		harness.require(planes != nullptr, "the first pipelined block has a plane");
		fill(planes[0], 1.0f);
		harness.expect(processor.process(Direction::Output) == Outcome::Processed, "the first pipelined block is accepted");
		harness.expect(planeIs(planes[0], 0.0f), "the first block of the open is silence");

		constexpr uint32_t seeded = 0xfffffffeu;
		eapo::asio::DaemonProcessorTestAccess::seedSequence(processor, Direction::Output, seeded);
		eapo::ipc::RingLane& lane = state->header->lanes[static_cast<unsigned>(Direction::Output)];
		WriteRelease(&lane.sequence, static_cast<LONG>(seeded));
		WriteRelease(&lane.completed, static_cast<LONG>(seeded));
		auto slot = [header = state->header, &lane](uint32_t sequence) {
			return reinterpret_cast<double*>(reinterpret_cast<unsigned char*>(header) + lane.slotOffset[sequence & 1]);
		};
		fill(slot(seeded), 0.25f);
		planes = processor.planes(Direction::Output);
		fill(planes[0], 2.0f);
		harness.expect(processor.process(Direction::Output) == Outcome::Processed, "sequence 0xffffffff returns its predecessor");
		harness.expect(planeIs(planes[0], 0.25f), "sequence 0xffffffff returns non-silent audio");

		WriteRelease(&lane.completed, static_cast<LONG>(0xffffffffu));
		fill(slot(0xffffffffu), 0.5f);
		planes = processor.planes(Direction::Output);
		fill(planes[0], 3.0f);
		harness.expect(processor.process(Direction::Output) == Outcome::Processed, "wrapped sequence 0 returns its predecessor");
		harness.expect(planeIs(planes[0], 0.5f), "wrapped sequence 0 returns non-silent audio");

		WriteRelease(&lane.completed, 0);
		fill(slot(0u), 0.75f);
		planes = processor.planes(Direction::Output);
		fill(planes[0], 4.0f);
		harness.expect(processor.process(Direction::Output) == Outcome::Processed, "wrapped sequence 1 returns its predecessor");
		harness.expect(planeIs(planes[0], 0.75f), "wrapped sequence 1 does not insert another silent block");
		processor.close();
	}

	eapo::asio::StreamFormat smallFormat();

	// Audit #348, maintainer decision: a pipelined block that is late (the
	// previous result not back yet, or the host two blocks behind so this
	// one cannot even be published) used to put out its own original audio,
	// one block earlier than everything around it. It now puts out the
	// previous block's original audio, so the one-block delay holds.
	TEST_CASE(DaemonTests, testPipelinedLateHeldKeepsTheDelay)
	{
		test::TestDirectory directory(L"DaemonTests");
		const std::wstring configPath = writeConfig(directory, "Preamp: -6.0206 dB\n");
		StreamOptions options;
		options.configPath = configPath;
		options.processInput = false;
		options.mode = Mode::Pipelined;

		constexpr long frames = 64;
		auto control = std::make_shared<eapo::asio::ThreadHostControl>();
		auto processor = std::make_unique<DaemonProcessor>(
			std::make_unique<ThreadHostLink>(false, 0, control));
		DaemonProcessor* const observedProcessor = processor.get();
		FakeAsioConfig config;
		config.sampleType = ASIOSTInt32LSB;
		config.outputChannels = 1;
		config.inputChannels = 0;
		asiotest::Rig<> rig(daemonRig, config, options, {}, std::move(processor));
		FakeAsioDriver* fake = rig.fake;
		AsioWrapper* wrapper = rig.wrapper;
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTInt32LSB;
		asiotest::HostStub host(hostOptions);
		host.openChannels(0, 1);
		wrapper->init(nullptr);
		harness.requireEqual(host.createBuffers(wrapper, frames), ASE_OK, "createBuffers over the thread host");
		harness.requireEqual(wrapper->start(), ASE_OK, "start");

		// One period at a time after the host completed its sequence, so only
		// the deliberately held periods can be late.
		uint32_t nextSequence = 1;
		const auto pumpServed = [&](long periods) {
			for (long p = 0; p < periods; p++)
			{
				fake->pump(1);
				harness.require(eapo::asio::DaemonProcessorTestAccess::waitUntilCompleted(
					*observedProcessor, Direction::Output, nextSequence, completionTimeoutMs),
					"the thread host completes sequence " + std::to_string(nextSequence));
				nextSequence++;
			}
		};
		pumpServed(6);           // periods 0-5: silence, then each previous block processed
		control->holdHost(true);    // the host has served seq 6 (period 5) and keeps the next one
		fake->pump(1);           // period 6: seq 7 published (and held), seq 6 is back: processed
		fake->pump(1);           // period 7: seq 8 published, seq 7 held: Late
		fake->pump(1);           // period 8: seq 9 cannot be published (seq 7 not done): Late
		control->holdHost(false);
		harness.require(eapo::asio::DaemonProcessorTestAccess::waitUntilCompleted(
			*observedProcessor, Direction::Output, 8, completionTimeoutMs), "the released host completes the held sequences");
		nextSequence = 9;
		pumpServed(3);           // periods 9-11
		wrapper->stop();
		const eapo::asio::StreamStats stats = wrapper->stats();
		wrapper->disposeBuffers();

		const unsigned char* data = nullptr;
		unsigned long bytes = 0;
		fake->capturedOutput(0, &data, &bytes);
		SampleCodec codec;
		eapo::asio::findSampleCodec(ASIOSTInt32LSB, codec);
		std::vector<double> out(bytes / 4);
		codec.toDouble(data, out.data(), static_cast<unsigned>(out.size()));
		harness.requireEqual(out.size(), static_cast<size_t>(frames * 12), "twelve periods captured");
		harness.expectEqual(stats.late[0], 2ull, "the two held periods were late");
		harness.expectEqual(stats.gone[0], 0ull, "and nothing was Gone");

		// What the host wrote in period p, as the wrapper saw it: once
		// through the target's sample format.
		const auto dry = [&](long period) {
			std::vector<double> samples(static_cast<size_t>(frames));
			std::vector<unsigned char> quantized(static_cast<size_t>(frames) * 4);
			for (long n = 0; n < frames; n++)
				samples[static_cast<size_t>(n)] = static_cast<double>(
					host.outputSample(0, static_cast<uint64_t>(period) * frames + n));
			codec.fromDouble(samples.data(), quantized.data(), static_cast<unsigned>(frames));
			codec.toDouble(quantized.data(), samples.data(), static_cast<unsigned>(frames));
			return samples;
		};
		const auto periodIs = [&](long period, const std::vector<double>& expected, double gain) {
			for (long n = 0; n < frames; n++)
			{
				if (std::fabs(out[static_cast<size_t>(period * frames + n)] - expected[static_cast<size_t>(n)] * gain) > 1e-5f)
					return false;
			}
			return true;
		};
		constexpr double half = 0.5;   // -6.0206 dB
		harness.expect(periodIs(0, std::vector<double>(frames, 0.0), 1.0f), "the first period is silence");
		harness.expect(periodIs(5, dry(4), half), "before the hold, a period carries the previous one processed");
		harness.expect(periodIs(6, dry(5), half), "the period published as the host stopped still gets its predecessor processed");
		harness.expect(periodIs(7, dry(6), 1.0f), "a late period puts out the previous period's original audio");
		harness.expectFalse(periodIs(7, dry(7), 1.0f), "not its own");
		harness.expect(periodIs(8, dry(7), 1.0f), "a period dropped for a full ring does the same");
		harness.expectFalse(periodIs(8, dry(8), 1.0f), "not its own either");
		// Period 8 was never published, so the next result out is period 7's
		// (the one seq 8 carried), then the timeline runs on.
		harness.expect(periodIs(9, dry(7), half), "after the hold the host's results resume in order");
		harness.expect(periodIs(10, dry(9), half), "and the one-period delay is back");
		harness.expect(periodIs(11, dry(10), half), "and stays");
		rig.wrapper.reset();
		directory.removeAll();
	}

	// Audit #566 question 8: the engine host publishes the fixed delay of the
	// configuration each lane runs, and the daemon adapter reads it back from
	// the ring. "Delay: 37 samples" delays by exactly 37 samples
	// (docs/LatencyPolicy.md, "Delay the user chooses"). The figure is there
	// from open on: a DAW reads the latencies after createBuffers, before any
	// block, and a figure that only appeared with the first block would make
	// every such stream announce a change right after it started.
	TEST_CASE(DaemonTests, testDaemonReportsTheConfigurationDelayFromOpen)
	{
		test::TestDirectory directory(L"DaemonTests");
		const std::wstring configPath = writeConfig(directory, "Delay: 37 samples\n");
		StreamOptions options;
		options.configPath = configPath;
		options.processInput = false;
		options.mode = Mode::Sync;
		options.deadlineUs = 20000000;   // the delay, not timing (see testDaemonMatchesInProc)
		StreamFormat format = smallFormat();
		format.channels[static_cast<unsigned>(Direction::Input)] = 0;

		DaemonProcessor processor(std::make_unique<ThreadHostLink>());
		const OpenReport report = processor.open(format, options);
		harness.require(report.status == OpenReport::Status::Ok, "the daemon adapter opens over the thread host");
		harness.expectEqual(processor.engineLatencyFrames(Direction::Output), 37u,
			"the output lane reports the configuration's 37-sample delay before its first block");
		double** planes = processor.planes(Direction::Output);
		harness.require(planes != nullptr, "the output lane has planes");
		for (uint32_t c = 0; c < format.channels[static_cast<unsigned>(Direction::Output)]; c++)
			std::memset(planes[c], 0, sizeof(double) * format.frames);
		harness.expect(processor.process(Direction::Output) == Outcome::Processed, "the first block comes back processed");
		harness.expectEqual(processor.engineLatencyFrames(Direction::Output), 37u,
			"the output lane still reports the 37-sample delay after its first block");
		harness.expectEqual(processor.engineLatencyFrames(Direction::Input), 0u, "a lane the stream does not process reports none");
		processor.close();
		directory.removeAll();
	}

	// The serving loop writes the facts the device record reads: the one
	// attach procedure the host runs, over a heap ring, publishing into a
	// fake registry that AsioAPOInfo then reads (audit #348 C7).
	TEST_CASE(DaemonTests, testServeLoopPublishesTheFacts)
	{
		test::TestDirectory directory(L"DaemonTests");
		const std::wstring configPath = writeConfig(directory, "Preamp: 0 dB\n");
		const wchar_t* const targetClsid = L"{6D241B5E-CF73-4043-A85F-EF11D4670955}";
		eapo::asio::StreamFormat format = smallFormat();
		format.sampleRate = 44100.0;
		format.channels[1] = 4;
		wcsncpy_s(format.deviceName, L"Topping USB Audio Device", _TRUNCATE);
		wcsncpy_s(format.deviceGuid, targetClsid, _TRUNCATE);

		const uint32_t bytes = eapo::ipc::RingGeometry::totalBytes(format);
		void* region = _aligned_malloc(bytes, eapo::ipc::ringAlignment);
		harness.require(region != nullptr, "the ring is allocated");
		if (region == nullptr)
			return;
		std::memset(region, 0, bytes);
		HANDLE events[eapo::asio::RingEvents::count] = {};
		for (unsigned i = 0; i < eapo::asio::RingEvents::count; i++)
			events[i] = CreateEventW(nullptr, eapo::asio::RingEvents::table[i].manualReset ? TRUE : FALSE, FALSE, nullptr);
		HANDLE hostGone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		HANDLE producerGone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		HANDLE hostEntered = CreateEventW(nullptr, TRUE, FALSE, nullptr);

		test::FakeRegistry registry;
		eapo::asio::ServeOptions serve;
		serve.configPath = configPath;
		serve.proAudio = false;
		serve.idleWaitMs = 100;
		serve.registry = &registry;
		// Started before the producer formats the header, as the real host
		// is: the attach procedure waits for Announced.
		std::thread host([&] {
			SetEvent(hostEntered);
			eapo::asio::EngineHostCore::attachAndServe(region, bytes, eapo::asio::RingEvents::toSync(events, producerGone), serve, 4242);
			SetEvent(hostGone);
		});
		harness.requireEqual(WaitForSingleObject(hostEntered, 5000), static_cast<DWORD>(WAIT_OBJECT_0),
			"the host thread enters the attach procedure before the producer formats the ring");
		{
			eapo::ipc::RingProducer producer(region, format, GetCurrentProcessId(), eapo::asio::RingEvents::toSync(events, hostGone));
			harness.expect(producer.waitReady(20000) == eapo::ipc::RingState::Ready, "the serving loop attaches and becomes Ready");
			harness.expectEqual(producer.consumerPid(), 4242u, "with the pid it was given");
			producer.close();
		}
		host.join();

		eapo::asio::StreamShape shape;
		harness.require(eapo::asio::StreamFacts::read(registry, targetClsid, shape), "the loop published the stream's facts");
		harness.expectEqual(shape.sampleRate, 44100ul, "the sample rate");
		harness.expectEqual(shape.channels[0], 2ul, "the output channels");
		harness.expectEqual(shape.channels[1], 4ul, "the input channels");
		harness.expectEqual(shape.frames, static_cast<unsigned long>(format.frames), "the buffer size");
		eapo::asio::AsioTarget target;
		target.name = L"Topping USB Audio Device";
		target.clsid = targetClsid;
		AsioAPOInfo playback(target, false, registry);
		AsioAPOInfo capture(target, true, registry);
		harness.expectEqual(playback.getSampleRate(), 44100u, "the playback record reads the rate the host wrote");
		harness.expectEqual(playback.getChannelCount(), 2u, "and its channel count");
		harness.expectEqual(capture.getChannelCount(), 4u, "the capture record reads its own");

		for (HANDLE event : events)
			CloseHandle(event);
		CloseHandle(hostGone);
		CloseHandle(producerGone);
		CloseHandle(hostEntered);
		_aligned_free(region);
		directory.removeAll();
	}

	TEST_CASE(DaemonTests, testHostDeathIsGoneThenReopens)
	{
		test::TestDirectory directory(L"DaemonTests");
		const std::wstring configPath = writeConfig(directory, "Preamp: -6.0206 dB\n");
		StreamOptions options;
		options.configPath = configPath;
		options.processInput = false;
		options.deadlineUs = 2000000;
		options.mode = Mode::Sync;

		auto control = std::make_shared<eapo::asio::ThreadHostControl>();
		std::unique_ptr<IStreamProcessor> processor = std::make_unique<DaemonProcessor>(
			std::make_unique<ThreadHostLink>(false, 0, control));
		FakeAsioConfig config;
		config.outputChannels = 1;
		config.inputChannels = 0;
		asiotest::Rig<> rig(daemonRig, config, options, {}, std::move(processor));
		FakeAsioDriver* fake = rig.fake;
		AsioWrapper* wrapper = rig.wrapper;
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTInt32LSB;
		asiotest::HostStub host(hostOptions);
		host.openChannels(0, 1);
		wrapper->init(nullptr);
		harness.requireEqual(host.createBuffers(wrapper, 32), ASE_OK, "createBuffers over the thread host");
		harness.requireEqual(wrapper->start(), ASE_OK, "start");
		fake->pump(3);
		control->killHost();
		fake->pump(3);
		wrapper->stop();
		const eapo::asio::StreamStats stats = wrapper->stats();
		harness.expectEqual(stats.gone[0], 1ull, "the host's death shows up as one Gone block");
		harness.expect(stats.blocks[0] >= 4ull, "blocks were counted up to the death");
		harness.expectEqual(wrapper->start(), ASE_HWMalfunction, "start without a reopen fails loudly");
		wrapper->disposeBuffers();
		harness.expectEqual(host.createBuffers(wrapper, 32), ASE_OK, "a reopen starts a fresh host");
		harness.expectEqual(wrapper->start(), ASE_OK, "and the stream runs again");
		fake->pump(2);
		wrapper->stop();
		harness.expectEqual(wrapper->stats().gone[0], 0ull, "the fresh stream is not Gone");
		wrapper->disposeBuffers();
		rig.wrapper.reset();
		directory.removeAll();
	}

	TEST_CASE(DaemonTests, testMissingHostExecutableFailsLoudly)
	{
		StreamOptions options;
		options.daemonEndpoint = L"EAPO.ASIO.test.missing";
		options.daemonExePath = L"C:\\definitely\\not\\here\\EqualizerAPOHost.exe";
		options.readyTimeoutMs = 3000;
		options.processInput = false;
		FakeAsioConfig config;
		asiotest::Rig<> rig(daemonRig, config, options, {},
			std::make_unique<DaemonProcessor>(std::make_unique<eapo::asio::Win32HostLink>()));
		AsioWrapper* wrapper = rig.wrapper;
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = ASIOSTInt32LSB;
		asiotest::HostStub host(hostOptions);
		host.openChannels(0, 2);
		wrapper->init(nullptr);
		harness.expectEqual(host.createBuffers(wrapper, 64), ASE_HWMalfunction, "a missing host executable fails createBuffers");
		char message[124] = {};
		wrapper->getErrorMessage(message);
		harness.expect(std::string(message).find("missing") != std::string::npos, std::string("the error names the missing executable: ") + message);
		harness.expect(wrapper->state() == AsioWrapper::State::Initialized, "the wrapper stays Initialized");
		rig.wrapper.reset();
	}

	// Audit #348 TD-46: the 32-bit wrapper ships alone in the x86 folder and
	// looked for the host beside itself, so it could not start one.
	TEST_CASE(DaemonTests, testHostExecutableFallsBackToTheParentFolder)
	{
		test::TestDirectory directory(L"DaemonTests-host");
		const std::wstring x86 = directory.subdirectory(L"x86");
		const std::wstring parentHost = directory.path() + L"\\EqualizerAPOHost.exe";
		const std::wstring besideHost = x86 + L"\\EqualizerAPOHost.exe";
		HANDLE file = CreateFileW(parentHost.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
		CloseHandle(file);

		StreamOptions options;
		harness.expect(eapo::asio::Win32HostLink::hostExecutable(options, x86) == parentHost,
			"with no host beside the module, the parent folder's host is the one to start");
		file = CreateFileW(besideHost.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
		CloseHandle(file);
		harness.expect(eapo::asio::Win32HostLink::hostExecutable(options, x86) == besideHost,
			"a host beside the module comes first");
		options.daemonExePath = L"C:\\elsewhere\\EqualizerAPOHost.exe";
		harness.expect(eapo::asio::Win32HostLink::hostExecutable(options, x86) == options.daemonExePath,
			"and a path in the options comes before both");

		DeleteFileW(besideHost.c_str());
		DeleteFileW(parentHost.c_str());
		RemoveDirectoryW(x86.c_str());
		directory.removeAll();
	}

	// A test-owned server stands in for another program on the control pipe.
	// replyNever makes it read the request and then say nothing.
	class PipeSquatter
	{
	public:
		explicit PipeSquatter(const std::wstring& endpoint, bool disconnectOnAccept = false)
			: pipe_(CreateNamedPipeW(eapo::asio::HostNames::pipe(endpoint).c_str(), PIPE_ACCESS_DUPLEX,
				PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, PIPE_UNLIMITED_INSTANCES,
				sizeof(eapo::asio::HostOpenReply), sizeof(eapo::asio::HostOpenRequest), 0, nullptr)),
			release_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
			doneEvent_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
		{
			thread_ = std::thread([this, disconnectOnAccept] {
				const bool connected = ConnectNamedPipe(pipe_, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
				if (connected && disconnectOnAccept)
					DisconnectNamedPipe(pipe_);
				else if (connected)
				{
					eapo::asio::HostOpenRequest request;
					DWORD read = 0;
					requestRead_ = ReadFile(pipe_, &request, sizeof(request), &read, nullptr) && read == sizeof(request);
					WaitForSingleObject(release_, 30000);
				}
				SetEvent(doneEvent_);
			});
		}

		~PipeSquatter()
		{
			SetEvent(release_);
			const ULONGLONG deadline = GetTickCount64() + 30000;
			DWORD completion = WAIT_TIMEOUT;
			while (completion == WAIT_TIMEOUT && GetTickCount64() < deadline)
			{
				CancelSynchronousIo(thread_.native_handle());
				completion = WaitForSingleObject(doneEvent_, 10);
			}
			// A case-ending exception cannot escape this destructor (audit #467 TD-66).
			harness.requireOrDie(completion == WAIT_OBJECT_0,
				"the stand-in pipe server stops before its deadline");
			thread_.join();
			CloseHandle(pipe_);
			CloseHandle(release_);
			CloseHandle(doneEvent_);
		}

		PipeSquatter(const PipeSquatter&) = delete;
		PipeSquatter& operator=(const PipeSquatter&) = delete;

		bool created() const
		{
			return pipe_ != INVALID_HANDLE_VALUE;
		}

		bool requestRead() const
		{
			return requestRead_;
		}

	private:
		HANDLE pipe_;
		HANDLE release_;
		HANDLE doneEvent_;
		std::thread thread_;
		std::atomic<bool> requestRead_ = false;
	};

	eapo::asio::StreamFormat smallFormat()
	{
		eapo::asio::StreamFormat format;
		format.sampleRate = 48000.0;
		format.frames = 64;
		format.channels[0] = 2;
		format.channels[1] = 2;
		return format;
	}

	void checkPrecreatedStreamObject(const wchar_t* eventSuffix)
	{
		const std::wstring endpoint = L"EAPO.ASIO.test.mapping-squat." + std::to_wstring(GetCurrentProcessId());
		const uint32_t ringBytes = eapo::ipc::RingGeometry::totalBytes(smallFormat());
		std::vector<winutil::UniqueHandle> objects;
		objects.reserve(256);
		for (uint32_t serial = 1; serial <= 256; serial++)
		{
			const auto ring = eapo::asio::HostNames::ring(endpoint, GetCurrentProcessId(), serial);
			objects.emplace_back(eventSuffix == nullptr
				? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, ringBytes, ring.c_str())
				: CreateEventW(nullptr, TRUE, TRUE, eapo::asio::HostNames::event(ring, eventSuffix).c_str()));
			if (!objects.back())
				break;
		}
		harness.require(objects.size() == 256 && objects.back(), "pre-create the stream object serial range");

		StreamOptions options;
		options.daemonEndpoint = endpoint;
		options.daemonExePath = L"C:\\definitely\\not\\here\\EqualizerAPOHost.exe";
		options.readyTimeoutMs = 3000;
		eapo::asio::Win32HostLink link;
		eapo::asio::OpenReport report;
		std::unique_ptr<eapo::ipc::RingProducer> producer = link.open(smallFormat(), options, report);
		harness.expect(producer == nullptr, "the link refuses a stream object that another owner created first");
		const std::string error(report.message);
		harness.expect(error.find("already in use") != std::string::npos, "and reports the name collision before host startup: " + error);
		link.close(std::move(producer));
	}

	TEST_CASE(DaemonTests, testPrecreatedStreamMappingIsRefused)
	{
		checkPrecreatedStreamObject(nullptr);
	}

	TEST_CASE(DaemonTests, testPrecreatedStreamEventIsRefused)
	{
		namespace events = eapo::asio::RingEvents;
		checkPrecreatedStreamObject(events::table[events::count - 1].suffix);
	}

	TEST_CASE(DaemonTests, testAnotherProgramOnTheControlPipeIsRefused)
	{
		const std::wstring endpoint = L"EAPO.ASIO.test.squat." + std::to_wstring(GetCurrentProcessId());
		PipeSquatter squatter(endpoint);
		harness.require(squatter.created(), "the stand-in server holds the control pipe");

		StreamOptions options;
		options.daemonEndpoint = endpoint;
		options.daemonExePath = L"C:\\definitely\\not\\here\\EqualizerAPOHost.exe";
		options.readyTimeoutMs = 3000;
		eapo::asio::Win32HostLink link;
		eapo::asio::OpenReport report;
		std::unique_ptr<eapo::ipc::RingProducer> producer = link.open(smallFormat(), options, report);
		harness.expect(producer == nullptr, "the link does not use a pipe served by a program other than the host");
		const std::string error(report.message);
		harness.expect(error.find("held by another program") != std::string::npos, "and says so: " + error);
		harness.expectFalse(squatter.requestRead(), "the stand-in never receives the stream request");
		link.close(std::move(producer));
	}

	TEST_CASE(DaemonTests, anImmediateHostDisconnectReportsThePossibleAdministratorConflictToTheDaw)
	{
		StreamOptions options;
		options.daemonEndpoint = L"EAPO.ASIO.test.refusal." + std::to_wstring(GetCurrentProcessId());
		PipeSquatter server(options.daemonEndpoint, true);
		harness.require(server.created(), "the refusing server holds the control pipe");
		wchar_t self[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, self, MAX_PATH);
		options.daemonExePath = self;
		options.readyTimeoutMs = 20000;
		options.processInput = false;
		asiotest::Rig<> rig(daemonRig, FakeAsioConfig(), options, {},
			std::make_unique<DaemonProcessor>(std::make_unique<eapo::asio::Win32HostLink>()));
		asiotest::HostStub host(asiotest::HostStub::Options{});
		host.openChannels(0, 2);
		rig.wrapper->init(nullptr);
		harness.expectEqual(host.createBuffers(rig.wrapper, 64), ASE_HWMalfunction, "a refused connection fails createBuffers");
		char message[124] = {};
		rig.wrapper->getErrorMessage(message);
		harness.expect(std::string(message).find("administrator") != std::string::npos,
			std::string("the DAW gets the possible administrator conflict: ") + message);
		rig.wrapper.reset();
	}

	TEST_CASE(DaemonTests, testASilentServerTimesOut)
	{
		const std::wstring endpoint = L"EAPO.ASIO.test.silent." + std::to_wstring(GetCurrentProcessId());
		PipeSquatter squatter(endpoint);
		harness.require(squatter.created(), "the silent server holds the control pipe");

		wchar_t self[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, self, MAX_PATH);
		StreamOptions options;
		options.daemonEndpoint = endpoint;
		// The test process is the server here, so it passes the identity check
		// and only the missing reply is under test.
		options.daemonExePath = self;
		options.readyTimeoutMs = 200;
		eapo::asio::Win32HostLink link;
		eapo::asio::OpenReport report;
		const auto started = std::chrono::steady_clock::now();
		std::unique_ptr<eapo::ipc::RingProducer> producer = link.open(smallFormat(), options, report);
		const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
		const std::string error(report.message);
		harness.expect(producer == nullptr, "a server that never replies does not hang the open call");
		harness.expect(error.find("in time") != std::string::npos, "the error says the host did not answer in time: " + error);
		harness.expect(elapsed < 10000, "and the call gives up within seconds (" + std::to_string(elapsed) + " ms)");
		harness.expect(squatter.requestRead(), "the request itself was delivered");
		link.close(std::move(producer));
	}

	TEST_CASE(DaemonTests, testStreamHostRejectsAMissingRing)
	{
		eapo::asio::HostActivity activity;
		test::FakeRegistry registry;
		eapo::asio::StreamHost streams(activity, registry);
		eapo::asio::HostOpenRequest request;
		request.producerPid = GetCurrentProcessId();
		request.ringBytes = static_cast<uint32_t>(eapo::ipc::ringHeaderBytes);
		const std::wstring ringName = L"Local\\EAPO.ASIO.test.missing-ring." + std::to_wstring(GetCurrentProcessId());
		wcsncpy_s(request.ringName, ringName.c_str(), _TRUNCATE);
		const eapo::asio::HostOpenReply reply = streams.open(request);
		harness.expect(reply.status == static_cast<uint32_t>(eapo::asio::HostOpenStatus::BadRing),
			"the product stream host answers BadRing before accepting a ring it cannot open");
		streams.stop();
	}

	bool waitForPipe(const std::wstring& endpoint)
	{
		const std::wstring pipe = eapo::asio::HostNames::pipe(endpoint);
		const ULONGLONG deadline = GetTickCount64() + 20000;
		do
		{
			if (WaitNamedPipeW(pipe.c_str(), 20))
				return true;
			if (GetTickCount64() >= deadline)
				return false;
			Sleep(10);
		} while (true);
	}

	TEST_CASE(DaemonTests, testHostCommandLineAcceptsOnlyWholeLingerValuesInRangeAndReportsRejectedArguments)
	{
		FILE* logFile = nullptr;
		harness.require(tmpfile_s(&logFile) == 0 && logFile != nullptr, "host command-line log opens");
		Logging::useStream(logFile, false, true, false);
		const auto parse = [](std::initializer_list<std::wstring> arguments) {
			std::vector<std::wstring> storage(arguments);
			std::vector<wchar_t*> argv;
			for (size_t index = 0; index < storage.size(); index++)
				argv.push_back(storage[index].data());
			return eapo::asio::HostLaunch::parseCommandLine(static_cast<int>(argv.size()), argv.data());
		};

		harness.expectFalse(parse({L"host", L"--resident"}).editPipe, "a resident host does not request an edit server by default");
		harness.expect(parse({L"host", L"--linger", L"1000", L"--edit-pipe"}).editPipe, "--edit-pipe requests an edit server");
		harness.expectEqual(parse({L"host", L"--linger", L"1500"}).lingerMs, 1500u,
			"a whole linger value in range is accepted");
		harness.expectEqual(parse({L"host", L"--linger", L"600000"}).lingerMs, 600000u,
			"the maximum linger value is accepted");
		harness.expectEqual(parse({L"host", L"--linger", L"abc"}).lingerMs, 60000u,
			"letters fall back to the default linger value");
		harness.expectEqual(parse({L"host", L"--linger", L"-1"}).lingerMs, 60000u,
			"a negative value falls back to the default linger value");
		harness.expectEqual(parse({L"host", L"--linger", L"12x"}).lingerMs, 60000u,
			"trailing characters fall back to the default linger value");
		harness.expectEqual(parse({L"host", L"--linger", L"600001"}).lingerMs, 600000u,
			"a whole value above the host's range is held to the maximum");
		harness.expectEqual(parse({L"host", L"--linger", L"99999999999999999999"}).lingerMs, 600000u,
			"a whole value too large for 32 bits is held to the maximum");
		harness.expectEqual(parse({L"host", L"--unknown"}).lingerMs, 60000u,
			"an unknown argument is otherwise ignored");

		std::fflush(logFile);
		std::rewind(logFile);
		std::wstring log;
		wchar_t text[1024] = {};
		while (std::fgetws(text, 1024, logFile) != nullptr)
			log.append(text);
		Logging::useStream(stdout, true, true, false);
		std::fclose(logFile);
		harness.expect(log.find(L"--linger abc") != std::wstring::npos, "the malformed text value is reported");
		harness.expect(log.find(L"--linger -1") != std::wstring::npos, "the negative value is reported");
		harness.expect(log.find(L"--linger 12x") != std::wstring::npos, "the trailing characters are reported");
		harness.expect(log.find(L"--linger 600001") == std::wstring::npos, "a whole value above the range is not reported as ignored");
		harness.expect(log.find(L"--unknown") != std::wstring::npos, "the unknown argument is reported");
	}

	TEST_CASE(DaemonTests, theControlServerAnswersAfterClientsLeaveDuringConnect)
	{
		using namespace eapo::asio;
		HostActivity activity;
		HostControlOptions options;
		options.endpoint = L"EAPO.ASIO.test.vanish." + std::to_wstring(GetCurrentProcessId());
		options.resident = true;
		HostControlServer server(options, activity, [](HostOpenRequest) { return HostOpenReply(); });
		int result = -1;
		std::thread thread([&] { result = server.run(); });
		const std::wstring name = HostNames::pipe(options.endpoint);
		const auto connect = [&] {
			return winutil::UniqueHandle(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE,
				0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
		};
		const bool listening = waitForPipe(options.endpoint);
		const ULONGLONG deadline = GetTickCount64() + 20000;
		unsigned closed = 0;
		while (listening && closed < 128 && GetTickCount64() < deadline)
		{
			if (connect())
				++closed;
			else if (GetLastError() != ERROR_PIPE_BUSY)
				break;
		}
		HostOpenRequest request;
		request.ringBytes = static_cast<uint32_t>(eapo::ipc::ringHeaderBytes);
		wcscpy_s(request.ringName, L"test");
		HostOpenReply reply;
		winutil::UniqueHandle client;
		if (closed == 128 && waitForPipe(options.endpoint))
			client = connect();
		const ULONGLONG exchangeDeadline = GetTickCount64() + 20000;
		const bool answered = client && pipeTransfer(client.get(), true, &request, sizeof(request), exchangeDeadline) == ERROR_SUCCESS
			&& pipeTransfer(client.get(), false, &reply, sizeof(reply), exchangeDeadline) == ERROR_SUCCESS;
		client.reset();
		server.requestStop();
		thread.join();
		harness.expectEqual(closed, 128u, "all short-lived clients connect and close immediately");
		harness.expect(answered && reply.hostPid == GetCurrentProcessId() && reply.status == static_cast<uint32_t>(HostOpenStatus::Accepted),
			"the same control server still answers a normal client");
		harness.expectEqual(result, 0, "only the stop request ends the control server");
	}

	TEST_CASE(DaemonTests, theControlServerAnswersALegacyClientButRefusesALowProcess)
	{
		using namespace eapo::asio;
		HostActivity activity;
		HostControlOptions options;
		options.endpoint = L"EAPO.ASIO.test.legacy." + std::to_wstring(GetCurrentProcessId());
		options.resident = true;
		options.transferTimeoutMs = 60000;
		HostControlServer server(options, activity, [](HostOpenRequest) { return HostOpenReply(); });
		std::thread thread([&] { server.run(); });
		const std::wstring name = HostNames::pipe(options.endpoint);
		const DWORD child = waitForPipe(options.endpoint) ? test::tryLowIntegrityPipeChild(name) : ERROR_TIMEOUT;
		const DWORD inaccessible = test::tryLowIntegrityPipeChild(name, true);
		winutil::UniqueHandle legacy(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE,
			0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr));
		HostOpenRequest request;
		request.ringBytes = static_cast<uint32_t>(eapo::ipc::ringHeaderBytes);
		wcscpy_s(request.ringName, L"legacy");
		HostOpenReply reply;
		const ULONGLONG deadline = GetTickCount64() + 20000;
		const bool answered = legacy && pipeTransfer(legacy.get(), true, &request, sizeof(request), deadline) == ERROR_SUCCESS
			&& pipeTransfer(legacy.get(), false, &reply, sizeof(reply), deadline) == ERROR_SUCCESS;
		legacy.reset();
		server.requestStop();
		thread.join();
		harness.expectEqual(child, 0ul, "the control server disconnects a Low process without SQOS");
		harness.expectEqual(inaccessible, 0ul, "the control server disconnects a process it cannot query");
		harness.expect(answered && reply.hostPid == GetCurrentProcessId() && reply.status == static_cast<uint32_t>(HostOpenStatus::Accepted),
			"the control server accepts a legacy wrapper without SQOS");
	}

	TEST_CASE(DaemonTests, testHostControlServerWithWin32Client)
	{
		test::TestDirectory directory(L"DaemonTests-control");
		const std::wstring configPath = writeConfig(directory, "Preamp: 0 dB\n");
		const std::wstring endpoint = L"EAPO.ASIO.test.control." + std::to_wstring(GetCurrentProcessId());
		eapo::asio::HostActivity activity;
		test::FakeRegistry registry;
		eapo::asio::StreamHost rings(activity, registry);
		eapo::asio::HostControlOptions serverOptions;
		serverOptions.endpoint = endpoint;
		serverOptions.resident = true;
		// Keep a read timeout from masquerading as an integrity refusal.
		serverOptions.transferTimeoutMs = 60000;
		eapo::asio::HostControlServer server(serverOptions, activity,
			[&rings](eapo::asio::HostOpenRequest request) {return rings.open(request);});
		std::thread serverThread([&server] {server.run();});
		harness.require(waitForPipe(endpoint), "the real host control server starts listening");
		eapo::asio::HostOpenRequest request;
		const auto low = test::tryLowIntegrityPipe(eapo::asio::HostNames::pipe(endpoint), &request, sizeof(request));
		harness.expect(low.disconnected(), "the control server closes without replying to Low: open " + std::to_string(low.openError)
			+ ", exchange " + std::to_string(low.exchangeError) + ", read-only " + std::to_string(low.readOnly));

		wchar_t self[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, self, MAX_PATH);
		StreamOptions options;
		options.daemonEndpoint = endpoint;
		options.daemonExePath = self;
		options.configPath = configPath;
		options.readyTimeoutMs = 3000;
		options.lingerMs = (std::numeric_limits<uint32_t>::max)();
		for (unsigned attempt = 0; attempt < 2; attempt++)
		{
			eapo::asio::Win32HostLink link;
			eapo::asio::OpenReport report;
			std::unique_ptr<eapo::ipc::RingProducer> producer = link.open(smallFormat(), options, report);
			harness.require(producer != nullptr, "Win32HostLink receives an accepted request and Ready ring");
			link.close(std::move(producer));
		}
		harness.expectEqual(server.lingerMs(), eapo::asio::maxHostLingerMs, "a client linger is clamped to the documented maximum");
		// The server counts a handoff after it finishes a connection, which
		// can be after this thread's close returns; wait for the second one.
		constexpr uint64_t expectedHandoffs = 3; // One refusal, then two stream opens.
		const ULONGLONG handoffDeadline = GetTickCount64() + 20000;
		while (server.instanceHandoffs() < expectedHandoffs && GetTickCount64() < handoffDeadline)
			Sleep(1);
		harness.expect(server.instanceHandoffs() >= expectedHandoffs, "each next pipe instance existed before the connected one closed");
		server.requestStop();
		serverThread.join();
		rings.stop();
		directory.removeAll();
	}

	TEST_CASE(DaemonTests, testHostControlServerLogsHandlerExceptions)
	{
		FILE* logFile = nullptr;
		harness.require(tmpfile_s(&logFile) == 0 && logFile != nullptr, "control-handler exception log opens");
		Logging::useStream(logFile, false, true, false);
		const auto run = [&](const wchar_t* suffix, bool unknown) {
			const std::wstring endpoint = L"EAPO.ASIO.test.control-throw."
				+ std::to_wstring(GetCurrentProcessId()) + suffix;
			eapo::asio::HostActivity activity;
			eapo::asio::HostControlOptions serverOptions;
			serverOptions.endpoint = endpoint;
			serverOptions.resident = true;
			eapo::asio::HostControlServer server(serverOptions, activity,
				[unknown](eapo::asio::HostOpenRequest) -> eapo::asio::HostOpenReply {
					if (unknown)
						throw 7;
					throw std::runtime_error("scripted control exception");
				});
			std::thread serverThread([&server] {server.run();});
			const bool listening = waitForPipe(endpoint);
			if (listening)
			{
				wchar_t self[MAX_PATH] = {};
				GetModuleFileNameW(nullptr, self, MAX_PATH);
				StreamOptions options;
				options.daemonEndpoint = endpoint;
				options.daemonExePath = self;
				eapo::asio::Win32HostLink link;
				eapo::asio::OpenReport report;
				auto producer = link.open(smallFormat(), options, report);
				harness.expect(producer == nullptr, "a throwing control handler refuses the stream");
			}
			else
				harness.fail("the throwing control server starts listening");
			server.requestStop();
			serverThread.join();
		};
		run(L".cpp", false);
		run(L".unknown", true);
		std::fflush(logFile);
		std::rewind(logFile);
		std::wstring log;
		wchar_t text[1024] = {};
		while (std::fgetws(text, 1024, logFile) != nullptr)
			log.append(text);
		Logging::useStream(stdout, true, true, false);
		std::fclose(logFile);
		harness.expect(log.find(L"control open handler threw a C++ exception: scripted control exception") != std::wstring::npos,
			"the control-handler C++ exception log names the site and what()");
		harness.expect(log.find(L"control open handler threw an exception of unknown type") != std::wstring::npos,
			"the unknown control-handler exception log names the site");
	}

	TEST_CASE(DaemonTests, testHostControlServerLinger)
	{
		const std::wstring endpoint = L"EAPO.ASIO.test.linger." + std::to_wstring(GetCurrentProcessId());
		eapo::asio::HostActivity activity;
		eapo::asio::HostControlOptions options;
		options.endpoint = endpoint;
		options.lingerMs = 20;
		eapo::asio::HostControlServer server(options, activity,
			[](eapo::asio::HostOpenRequest) {return eapo::asio::HostOpenReply();});
		const auto started = std::chrono::steady_clock::now();
		std::thread serverThread([&server] {server.run();});
		serverThread.join();
		const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
		harness.expect(elapsed < 3000, "an idle control server leaves after its linger interval (" + std::to_string(elapsed) + " ms)");
	}
}
