/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The engine's life around its configurations: process() before or without
	one, the first load's publication channel, the swap channel's permit,
	channel expansion under an empty configuration, the crossfade on reload,
	a failed reload that keeps the active configuration, and the config
	watcher (directory backoff, path changes, watched registry keys).
*/

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

#include "engine/ConfigSwapChannel.h"
#include "engine/ConfigWatcher.h"
#include "platform/windows/FileSharingRetry.h"
#include "platform/windows/Win32Event.h"
#include "platform/windows/Win32Resource.h"
#include "runtime/ipc/SendRing.h"
#include "runtime/ipc/SendRingWin32.h"
#include "runtime/memory/AlignedMemory.h"
#include "services/registry/RegistryPaths.h"
#include "Tests/FakeRegistry.h"

#include "EngineOrchestrationTestSupport.h"

namespace
{
class ImmediateRetryPolicy final : public FileSharingRetryPolicy
{
public:
	ULONGLONG now() const override
	{
		return elapsedMilliseconds;
	}

	bool wait(HANDLE, DWORD milliseconds) const override
	{
		++waitCount;
		elapsedMilliseconds += milliseconds;
		return false;
	}

	mutable ULONGLONG elapsedMilliseconds = 0;
	mutable unsigned waitCount = 0;
};

template<typename Predicate>
bool waitForCondition(Predicate&& predicate, std::chrono::milliseconds timeout)
{
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	while (std::chrono::steady_clock::now() < deadline)
	{
		if (predicate())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return predicate();
}
}

// process() can arrive before initialize(), and initialize() can finish
// without loading any configuration (unreadable ConfigPath and no custom
// path). Both leave currentConfig null; every overload must pass audio
// through instead of dereferencing it inside audiodg.exe.
TEST_CASE(EngineOrchestrationTests, testProcessWithoutConfigurationDoesNotCrash)
{
	FilterEngine engine;

	const unsigned frames = 16;
	std::vector<float> inputF((size_t)2 * frames, 0.25f);
	std::vector<float> outputF((size_t)2 * frames, -1.0f);
	engine.process(outputF.data(), inputF.data(), frames);

	std::vector<double> inputD((size_t)2 * frames, 0.25);
	std::vector<double> outputD((size_t)2 * frames, -1.0);
	engine.process(outputD.data(), inputD.data(), frames);

	std::vector<float> planarFIn((size_t)2 * frames, 0.25f);
	std::vector<float> planarFOut((size_t)2 * frames, -1.0f);
	float* inF[2] = {planarFIn.data(), planarFIn.data() + frames};
	float* outF[2] = {planarFOut.data(), planarFOut.data() + frames};
	engine.process(outF, inF, frames);

	std::vector<double> planarDIn((size_t)2 * frames, 0.25);
	std::vector<double> planarDOut((size_t)2 * frames, -1.0);
	double* inD[2] = {planarDIn.data(), planarDIn.data() + frames};
	double* outD[2] = {planarDOut.data(), planarDOut.data() + frames};
	engine.process(outD, inD, frames);

	// Reaching this line is the point: no null dereference. Before
	// initialize() the channel counts are zero, so the bypass copies nothing
	// and the output buffers stay untouched.
	harness.expect(outputF[0] == -1.0f && outputD[0] == -1.0
		&& planarFOut[0] == -1.0f && planarDOut[0] == -1.0,
		"process() without a configuration wrote output despite zero channel counts");
}

// Audit #467 TD-10: a host block larger than maxFrameCount must never reach a
// configuration or filter. Every public layout bypasses it without touching
// guards, and the next valid block still runs the configured filter.
TEST_CASE(EngineOrchestrationTests, testOversizedHostBlocksBypassEveryProcessLayout)
{
	constexpr unsigned maxFrames = 8;
	constexpr unsigned oversizedFrames = maxFrames + 1;
	constexpr unsigned channels = 2;
	constexpr size_t guardSamples = 4;
	const std::wstring configPath = writeConfig(harness, L"oversized-block.txt",
		"Preamp: -6.0206 dB\n");
	FilterEngine engine;
	initializeEngine(engine, 48000, channels, maxFrames, configPath);

	const size_t interleavedSamples = static_cast<size_t>(oversizedFrames) * channels;
	std::vector<float> floatInput(interleavedSamples + guardSamples, -77.0f);
	std::vector<float> floatOutput(interleavedSamples + guardSamples, -88.0f);
	for (size_t sample = 0; sample < interleavedSamples; ++sample)
		floatInput[sample] = static_cast<float>(sample + 1) / 32.0f;
	engine.process(floatOutput.data(), floatInput.data(), oversizedFrames);
	for (size_t sample = 0; sample < interleavedSamples; ++sample)
		harness.expectEqual(floatOutput[sample], floatInput[sample],
			"oversized float-interleaved block did not pass through unchanged");
	for (size_t sample = interleavedSamples; sample < floatOutput.size(); ++sample)
	{
		harness.expectEqual(floatInput[sample], -77.0f,
			"oversized float-interleaved processing wrote past its input");
		harness.expectEqual(floatOutput[sample], -88.0f,
			"oversized float-interleaved processing wrote past its output");
	}

	std::vector<double> doubleInput(interleavedSamples + guardSamples, -77.0);
	std::vector<double> doubleOutput(interleavedSamples + guardSamples, -88.0);
	for (size_t sample = 0; sample < interleavedSamples; ++sample)
		doubleInput[sample] = static_cast<double>(sample + 1) / 32.0;
	engine.process(doubleOutput.data(), doubleInput.data(), oversizedFrames);
	for (size_t sample = 0; sample < interleavedSamples; ++sample)
		harness.expectEqual(doubleOutput[sample], doubleInput[sample],
			"oversized double-interleaved block did not pass through unchanged");
	for (size_t sample = interleavedSamples; sample < doubleOutput.size(); ++sample)
	{
		harness.expectEqual(doubleInput[sample], -77.0,
			"oversized double-interleaved processing wrote past its input");
		harness.expectEqual(doubleOutput[sample], -88.0,
			"oversized double-interleaved processing wrote past its output");
	}

	std::array<std::vector<float>, channels> planarInput;
	std::array<std::vector<float>, channels> planarOutput;
	std::array<float*, channels> planarInputPointers;
	std::array<float*, channels> planarOutputPointers;
	for (unsigned channel = 0; channel < channels; ++channel)
	{
		planarInput[channel].assign(oversizedFrames + guardSamples, -77.0f);
		planarOutput[channel].assign(oversizedFrames + guardSamples, -88.0f);
		for (unsigned frame = 0; frame < oversizedFrames; ++frame)
			planarInput[channel][frame] = static_cast<float>(channel * 16 + frame + 1) / 32.0f;
		planarInputPointers[channel] = planarInput[channel].data();
		planarOutputPointers[channel] = planarOutput[channel].data();
	}
	engine.process(planarOutputPointers.data(), planarInputPointers.data(), oversizedFrames);
	for (unsigned channel = 0; channel < channels; ++channel)
	{
		for (unsigned frame = 0; frame < oversizedFrames; ++frame)
			harness.expectEqual(planarOutput[channel][frame], planarInput[channel][frame],
				"oversized float-planar block did not pass through unchanged");
		for (size_t frame = oversizedFrames; frame < planarOutput[channel].size(); ++frame)
		{
			harness.expectEqual(planarInput[channel][frame], -77.0f,
				"oversized float-planar processing wrote past its input");
			harness.expectEqual(planarOutput[channel][frame], -88.0f,
				"oversized float-planar processing wrote past its output");
		}
	}

	std::array<std::vector<double>, channels> planarDoubleInput;
	std::array<std::vector<double>, channels> planarDoubleOutput;
	std::array<double*, channels> planarDoubleInputPointers;
	std::array<double*, channels> planarDoubleOutputPointers;
	for (unsigned channel = 0; channel < channels; ++channel)
	{
		planarDoubleInput[channel].assign(oversizedFrames + guardSamples, -77.0);
		planarDoubleOutput[channel].assign(oversizedFrames + guardSamples, -88.0);
		for (unsigned frame = 0; frame < oversizedFrames; ++frame)
			planarDoubleInput[channel][frame] = static_cast<double>(channel * 16 + frame + 1) / 32.0;
		planarDoubleInputPointers[channel] = planarDoubleInput[channel].data();
		planarDoubleOutputPointers[channel] = planarDoubleOutput[channel].data();
	}
	engine.process(planarDoubleOutputPointers.data(), planarDoubleInputPointers.data(), oversizedFrames);
	for (unsigned channel = 0; channel < channels; ++channel)
	{
		for (unsigned frame = 0; frame < oversizedFrames; ++frame)
			harness.expectEqual(planarDoubleOutput[channel][frame], planarDoubleInput[channel][frame],
				"oversized double-planar block did not pass through unchanged");
		for (size_t frame = oversizedFrames; frame < planarDoubleOutput[channel].size(); ++frame)
		{
			harness.expectEqual(planarDoubleInput[channel][frame], -77.0,
				"oversized double-planar processing wrote past its input");
			harness.expectEqual(planarDoubleOutput[channel][frame], -88.0,
				"oversized double-planar processing wrote past its output");
		}
	}

	std::vector<float> validInput(static_cast<size_t>(maxFrames) * channels, 1.0f);
	std::vector<float> validOutput(static_cast<size_t>(maxFrames) * channels, -1.0f);
	engine.process(validOutput.data(), validInput.data(), maxFrames);
	harness.expectNear(validOutput[0], 0.5f, 1e-3f,
		"a valid block after oversized bypass did not run the configured filter");
}

// initialize() seeds an empty active configuration and publishes the requested
// file through the same worker->RT channel used by every later reload. Before
// the first audio block consumes it, the public state query must conservatively
// report the pending transition instead of treating the config as directly
// installed.
TEST_CASE(EngineOrchestrationTests, testInitialLoadUsesPublicationChannel)
{
	const std::wstring configPath = writeConfig(harness, L"initial-publication.txt",
		"Preamp: -6.0206 dB\n");

	FilterEngine engine;
	const std::wstring deviceName = L"EngineOrchestrationTests";
	EngineSetup setup{EngineHost::Test};
	setup.inputChannelCount = 2;
	setup.realChannelCount = 2;
	setup.outputChannelCount = 2;
	setup.maxFrameCount = 16;
	setup.customPath = configPath;
	setup.deviceName = deviceName;
	setup.connectionName = L"File";
	engine.initialize(setup);

	harness.expect(engine.hasStatefulOrTailFilters(),
		"initial configuration bypassed the worker-to-RT publication channel");
}

TEST_CASE(EngineOrchestrationTests, testConfigSwapChannelPermitRoundTrip)
{
	using TestChannel = ConfigSwapChannel<std::unique_ptr<int>>;

	TestChannel channel;
	channel.reset(std::make_unique<int>(1));
	harness.require(channel.acquirePublishPermit(0),
		"fresh config channel did not grant its producer permit");
	channel.publish(std::make_unique<int>(2));
	harness.expect(channel.hasPending(), "published config was not visible to the RT side");
	harness.expectEqual(*channel.current(), 1, "publish replaced current before RT acquisition");

	channel.completeTransition();
	harness.expectFalse(channel.hasPending(), "completed transition stayed pending");
	harness.expectEqual(*channel.current(), 2, "completed transition did not promote pending config");
	harness.require(channel.acquirePublishPermit(0),
		"RT completion did not return the producer permit");
	channel.releasePublishPermit();

	harness.require(channel.acquirePublishPermit(0),
		"config channel did not grant a permit before reset");
	channel.publish(std::make_unique<int>(3));
	channel.reset(std::make_unique<int>(4));
	harness.expectFalse(channel.hasPending(), "reset kept a discarded pending config");
	harness.expectEqual(*channel.current(), 4, "reset did not install its seed config");
	harness.require(channel.acquirePublishPermit(0),
		"reset discarded a pending config without returning its permit");
	channel.releasePublishPermit();

	// Audit #467 TD-09: reset may return a permit only for a published slot it
	// discards. A producer that acquired the permit but has not published owns it.
	harness.require(channel.acquirePublishPermit(0),
		"config channel did not grant the unpublished producer a permit");
	channel.reset(std::make_unique<int>(5));
	harness.expectFalse(channel.acquirePublishPermit(0),
		"reset returned a permit that belonged to an unpublished producer");
	channel.publish(std::make_unique<int>(6));
	channel.completeTransition();
	harness.require(channel.acquirePublishPermit(0),
		"publishing after reset leaked the producer permit");
	channel.releasePublishPermit();
}

// Audit #422 E5: loadConfig owns the publication permit. A second producer
// waits until the audio thread consumes the pending initial configuration
// instead of replacing that slot.
TEST_CASE(EngineOrchestrationTests, testLoadConfigOwnsPublicationPermit)
{
	const std::wstring configA = writeConfig(harness, L"permit-a.txt", "Preamp: -3 dB\n");
	const std::wstring configB = writeConfig(harness, L"permit-b.txt", "Preamp: -9 dB\n");
	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 16, configA);

	Win32Event reloadStarted(true, false);
	Win32Event reloadCompleted(true, false);
	std::atomic<bool> loaded = false;
	std::thread reload([&] {
		reloadStarted.set();
		loaded.store(engine.loadConfig(configB));
		reloadCompleted.set();
	});
	harness.require(WaitForSingleObject(reloadStarted.get(), 2000) == WAIT_OBJECT_0,
		"the second configuration loader starts");
	harness.expect(WaitForSingleObject(reloadCompleted.get(), 20) == WAIT_TIMEOUT,
		"the second configuration waits while the initial publication is pending");

	processDcBlock(engine, 1.0f, 1.0f, 16);
	const bool completed = WaitForSingleObject(reloadCompleted.get(), 2000) == WAIT_OBJECT_0;
	harness.expect(completed,
		"consuming the initial publication releases the second configuration loader");
	reload.join();
	harness.expect(loaded.load(), "the waiting configuration load publishes successfully");
}

// Audit #566 TD-84: initialize() runs while its host has stopped the audio
// thread, so it must take over a slot another configuration loader published.
TEST_CASE(EngineOrchestrationTests, testLiveReinitializeReturnsWithoutTheAudioThread)
{
	const std::wstring configA = writeConfig(harness, L"reinitialize-no-audio-a.txt", "Preamp: -3 dB\n");
	const std::wstring configB = writeConfig(harness, L"reinitialize-no-audio-b.txt", "Preamp: -20 dB\n");
	const std::wstring configC = writeConfig(harness, L"reinitialize-no-audio-c.txt", "Preamp: -6.0206 dB\n");
	FilterEngine engine;
	initializeEngine(engine, 1600, 2, 16, configA);

	Win32Event reloadStarted(true, false);
	Win32Event reloadCompleted(true, false);
	Win32Event reinitializeStarted(true, false);
	Win32Event reinitializeCompleted(true, false);
	std::atomic<bool> reloaded = false;

	std::thread reload([&] {
		reloadStarted.set();
		reloaded.store(engine.loadConfig(configB));
		reloadCompleted.set();
	});
	harness.require(WaitForSingleObject(reloadStarted.get(), 20000) == WAIT_OBJECT_0,
		"the competing configuration loader starts");
	harness.expect(WaitForSingleObject(reloadCompleted.get(), 20) == WAIT_TIMEOUT,
		"the competing loader waits behind the unconsumed initial publication");

	const EngineSetup setup = testEngineSetup(1600, 2, 2, 16, configC);
	std::thread reinitialize([&] {
		reinitializeStarted.set();
		engine.initialize(setup);
		reinitializeCompleted.set();
	});
	harness.require(WaitForSingleObject(reinitializeStarted.get(), 20000) == WAIT_OBJECT_0,
		"the live engine re-initialization starts");

	bool reinitializeFinished =
		WaitForSingleObject(reinitializeCompleted.get(), 20000) == WAIT_OBJECT_0;
	harness.expect(reinitializeFinished,
		"live re-initialization returns without waiting for the audio thread");
	if (!reinitializeFinished)
	{
		// A red run must release the blocked helper instead of hanging the suite.
		processDcBlock(engine, 1.0f, 1.0f, 16);
		reinitializeFinished =
			WaitForSingleObject(reinitializeCompleted.get(), 20000) == WAIT_OBJECT_0;
	}

	reinitialize.join();

	std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 16);
	bool reloadFinished =
		WaitForSingleObject(reloadCompleted.get(), 20000) == WAIT_OBJECT_0;
	if (!reloadFinished)
	{
		processDcBlock(engine, 1.0f, 1.0f, 16);
		reloadFinished =
			WaitForSingleObject(reloadCompleted.get(), 20000) == WAIT_OBJECT_0;
	}
	reload.join();

	harness.expect(reinitializeFinished,
		"the blocked re-initialization helper is released during test cleanup");
	harness.expect(reloadFinished,
		"the competing configuration loader finishes during test cleanup");
	harness.expect(reloaded.load(), "the competing configuration loader publishes successfully");
	harness.expectNear(output[0], 0.5f, 1e-3f,
		"the configuration supplied to re-initialization is the one that runs");
}

// Audit #467 TD-09: re-initializing discards the unconsumed initial slot, and
// the permit released for that slot may go to only one producer. A loader is
// waiting for the permit when the engine is initialized again; whichever of the
// two publishes first, one permit exists afterwards.
// Since audit #566 TD-84 the re-initialization returns without the audio thread
// (it takes over a slot the loader published), so this test processes a block
// only after initialize() has returned. A host stops its audio thread for that
// call, and a block processed meanwhile races the slot being dropped: the
// earlier form of this test did that and ended in an access violation at times.
TEST_CASE(EngineOrchestrationTests, testLiveReinitializeKeepsOnePublishPermitOwner)
{
	const std::wstring configA = writeConfig(harness, L"reinitialize-permit-a.txt", "Preamp: -3 dB\n");
	const std::wstring configB = writeConfig(harness, L"reinitialize-permit-b.txt", "Preamp: -9 dB\n");
	const std::wstring configC = writeConfig(harness, L"reinitialize-permit-c.txt", "Preamp: -12 dB\n");
	const std::wstring configD = writeConfig(harness, L"reinitialize-permit-d.txt", "Preamp: -15 dB\n");
	const std::wstring configE = writeConfig(harness, L"reinitialize-permit-e.txt", "Preamp: -18 dB\n");
	FilterEngine engine;
	initializeEngine(engine, 1600, 2, 16, configA);

	// The waits below that expect something to happen are long: the suite shares
	// a contended runner and also runs under AddressSanitizer. Each ends at once
	// when the code is right.
	constexpr DWORD kHappensMs = 20000;
	// Each block consumes a published slot, which lets a waiting loader publish.
	const auto processUntil = [&](HANDLE completed) {
		for (int block = 0; block < 200; block++)
		{
			processDcBlock(engine, 1.0f, 1.0f, 16);
			if (WaitForSingleObject(completed, 100) == WAIT_OBJECT_0)
				return true;
		}
		return false;
	};

	Win32Event reloadStarted(true, false);
	Win32Event reloadCompleted(true, false);
	Win32Event reinitializeStarted(true, false);
	Win32Event reinitializeCompleted(true, false);
	std::atomic<bool> reloaded = false;

	std::thread reload([&] {
		reloadStarted.set();
		reloaded.store(engine.loadConfig(configB));
		reloadCompleted.set();
	});
	const bool reloadRan = WaitForSingleObject(reloadStarted.get(), kHappensMs) == WAIT_OBJECT_0;
	harness.expect(reloadRan, "the loader waiting behind the initial publication starts");
	harness.expect(WaitForSingleObject(reloadCompleted.get(), 20) == WAIT_TIMEOUT,
		"the loader is waiting before re-initialization starts");

	const EngineSetup setup = testEngineSetup(1600, 2, 2, 16, configC);
	std::thread reinitialize([&] {
		reinitializeStarted.set();
		engine.initialize(setup);
		reinitializeCompleted.set();
	});
	const bool reinitializeRan = WaitForSingleObject(reinitializeStarted.get(), kHappensMs) == WAIT_OBJECT_0;
	harness.expect(reinitializeRan, "the live engine re-initialization starts");
	bool reinitializeFinished = WaitForSingleObject(reinitializeCompleted.get(), kHappensMs) == WAIT_OBJECT_0;
	harness.expect(reinitializeFinished,
		"the re-initialization returns while no block is processed");
	// A red run releases the helper instead of hanging the suite.
	if (!reinitializeFinished)
		reinitializeFinished = processUntil(reinitializeCompleted.get());
	reinitialize.join();

	// The loader either published before the re-initialization took its slot
	// over, or is still waiting behind the slot the re-initialization published.
	const bool reloadFinished = processUntil(reloadCompleted.get());
	harness.expect(reloadFinished, "the waiting loader publishes once blocks are processed again");
	reload.join();
	harness.expect(reloaded.load(), "the explicit loader publishes successfully");
	// Whatever the loader published last is consumed, so the permit is back.
	processDcBlock(engine, 1.0f, 1.0f, 16);

	// One permit: a load publishes and keeps it, and the next loader waits until
	// a block consumes that slot. With two permits the second would not wait.
	harness.expect(engine.loadConfig(configD), "a loader publishes after the race");
	Win32Event secondStarted(true, false);
	Win32Event secondCompleted(true, false);
	std::atomic<bool> secondLoaded = false;
	std::thread second([&] {
		secondStarted.set();
		secondLoaded.store(engine.loadConfig(configE));
		secondCompleted.set();
	});
	const bool secondRan = WaitForSingleObject(secondStarted.get(), kHappensMs) == WAIT_OBJECT_0;
	harness.expect(secondRan, "the second loader starts");
	harness.expect(WaitForSingleObject(secondCompleted.get(), 100) == WAIT_TIMEOUT,
		"a second loader waits while the first one's slot is unconsumed");
	const bool secondFinished = processUntil(secondCompleted.get());
	harness.expect(secondFinished, "consuming the slot releases the waiting loader");
	second.join();
	harness.expect(secondLoaded.load(), "the second loader publishes successfully");
}

// Windows may give a render APO fewer input channels than the endpoint output
// layout (for example, a stereo application stream feeding an 8-channel
// endpoint). An empty configuration is still responsible for adapting that
// connection: preserve the real input channels and silence the extra outputs.
TEST_CASE(EngineOrchestrationTests, testEmptyConfigurationExpandsRenderChannels)
{
	const std::wstring configPath = writeConfig(harness, L"empty-channel-expansion.txt",
		"# All filters are disabled\n");

	FilterEngine engine;
	const std::wstring deviceName = L"EngineOrchestrationTests";
	EngineSetup setup{EngineHost::Test};
	setup.inputChannelCount = 2;
	setup.realChannelCount = 2;
	setup.outputChannelCount = 8;
	setup.maxFrameCount = 16;
	setup.customPath = configPath;
	setup.deviceName = deviceName;
	setup.connectionName = L"File";
	engine.initialize(setup);

	constexpr unsigned frames = 4;
	float input[frames * 2] = {
		0.25f, -0.5f,
		0.5f, -0.25f,
		0.75f, 0.125f,
		1.0f, 0.0f
	};
	auto expectExpanded = [&](const float* output, const std::string& layout) {
		for (unsigned frame = 0; frame < frames; ++frame)
		{
			harness.expectEqual(output[frame * 8], input[frame * 2],
				layout + " preserves the left input channel while expanding");
			harness.expectEqual(output[frame * 8 + 1], input[frame * 2 + 1],
				layout + " preserves the right input channel while expanding");
			for (unsigned channel = 2; channel < 8; ++channel)
				harness.expectEqual(output[frame * 8 + channel], 0.0f,
					layout + " silences an added output channel");
		}
	};

	float output[frames * 8];
	std::fill_n(output, frames * 8, -1.0f);
	engine.process(output, input, frames);
	expectExpanded(output, "distinct-buffer empty config");

	float inPlace[frames * 8];
	std::fill_n(inPlace, frames * 8, -1.0f);
	std::copy_n(input, frames * 2, inPlace);
	engine.process(inPlace, inPlace, frames);
	expectExpanded(inPlace, "in-place empty config");
}

// Audit #422 E2/TD-01: the seed and loaded configurations use one channel
// count rule. Both asymmetric shapes accepted by the APO must survive their
// first block, when the pending initial load still reads and writes the seed.
TEST_CASE(EngineOrchestrationTests, testSeedConfigurationSupportsAsymmetricChannels)
{
	const std::wstring configPath = writeConfig(harness, L"empty-asymmetric.txt",
		"# All filters are disabled\n");

	auto processShape = [&](bool capture, unsigned realChannels,
		unsigned outputChannels, const char* label) {
		FilterEngine engine;
		EngineSetup setup{EngineHost::Test};
		setup.inputChannelCount = realChannels;
		setup.realChannelCount = realChannels;
		setup.outputChannelCount = outputChannels;
		setup.maxFrameCount = 16;
		setup.customPath = configPath;
		setup.capture = capture;
		setup.deviceName = L"EngineOrchestrationTests";
		setup.connectionName = L"File";
		engine.initialize(setup);

		constexpr unsigned frames = 4;
		std::vector<float> input(static_cast<size_t>(frames) * realChannels);
		std::vector<float> output(static_cast<size_t>(frames) * outputChannels, -1.0f);
		for (unsigned frame = 0; frame < frames; ++frame)
			for (unsigned channel = 0; channel < realChannels; ++channel)
				input[static_cast<size_t>(frame) * realChannels + channel]
					= static_cast<float>(10 * frame + channel + 1);
		engine.process(output.data(), input.data(), frames);

		for (unsigned frame = 0; frame < frames; ++frame)
		{
			for (unsigned channel = 0; channel < outputChannels; ++channel)
			{
				const bool monoUpmix = realChannels == 1 && outputChannels >= 2
					&& channel == 1;
				const float expected = channel < realChannels || monoUpmix
					? input[static_cast<size_t>(frame) * realChannels]
					: 0.0f;
				harness.expectEqual(
					output[static_cast<size_t>(frame) * outputChannels + channel],
					expected, label);
			}
		}
	};

	processShape(false, 2, 1,
		"render 2-in/1-out seed preserves the output channel");
	processShape(true, 1, 2,
		"capture 1-in/2-out seed preserves the engine's mono-to-stereo upmix");
}

// Loading a new config while processing must crossfade smoothly from the old
// configuration to the new one (transitionLength = sampleRate / 100 samples),
// not step. Drives DC through a -6.0206 dB config, swaps to -20 dB, and
// checks continuity, bounds, progress, and convergence.
TEST_CASE(EngineOrchestrationTests, testConfigSwapCrossfades)
{
	const unsigned sampleRate = 48000;
	const unsigned blockFrames = 120;

	std::wstring configA = writeConfig(harness, L"transition_a.txt", "Preamp: -6.0206 dB\n");
	std::wstring configB = writeConfig(harness, L"transition_b.txt", "Preamp: -20 dB\n");

	FilterEngine engine;
	initializeEngine(engine, sampleRate, 2, 480, configA);

	// The engine's real crossfade length; do not re-derive its formula here.
	// A zero length would leave the sampled transition empty, so the midpoint
	// read below needs this as a gating check.
	const unsigned transitionLength = engine.getTransitionLength();
	harness.require(transitionLength > 0, "engine reported no transition length after initialize");

	// Settle on config A.
	std::vector<float> settled = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(settled[0], 0.5f, 1e-3f, "engine did not settle on the initial config");

	// loadConfig with an existing currentConfig installs nextConfig and arms
	// the transition; process() then plays the crossfade.
	engine.loadConfig(configB);

	const float target = std::pow(10.0f, -20.0f / 20.0f); // 0.1
	std::vector<float> transition;
	for (unsigned block = 0; block * blockFrames < transitionLength; block++)
	{
		std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, blockFrames);
		for (unsigned i = 0; i < blockFrames; i++)
			transition.push_back(output[(size_t)i * 2]);
	}

	// Continuity: with a raised-cosine table over 480 samples and a 0.4 gain
	// span, adjacent samples may differ by ~0.0013; 0.01 leaves wide margin
	// while still failing hard on a step change.
	float previous = 0.5f;
	float maxDelta = 0.0f;
	for (float sample : transition)
	{
		maxDelta = std::max(maxDelta, std::fabs(sample - previous));
		previous = sample;
		harness.expect(sample <= 0.5f + 1e-3f && sample >= target - 1e-3f,
			"transition output left the [new gain, old gain] range");
	}
	harness.expect(maxDelta < 0.01f, "transition stepped instead of crossfading");

	// Progress: halfway through the transition the gain must sit strictly
	// between the two configs.
	float midway = transition[transition.size() / 2];
	harness.expect(midway < 0.49f && midway > 0.11f, "transition did not progress between the two configs");

	// Convergence: after the transition the new config is in sole control.
	std::vector<float> after = processDcBlock(engine, 1.0f, 1.0f, 480);
	float finalLeft = after[(size_t)478 * 2 + 0];
	float finalRight = after[(size_t)478 * 2 + 1];
	harness.expectNear(finalLeft, target, 1e-4f, "left channel did not converge to the new config gain");
	harness.expectNear(finalRight, target, 1e-4f, "right channel did not converge to the new config gain");
}

TEST_CASE(EngineOrchestrationTests, testDoublePlanarMatchesDoubleInterleavedAcrossConfigSwap)
{
	constexpr unsigned sampleRate = 6400;
	constexpr unsigned frames = 64;
	for (unsigned channels : {2u, 6u})
	{
		const std::wstring suffix = std::to_wstring(channels);
		const std::wstring configA = writeConfig(harness, L"double-planar-a-" + suffix + L".txt",
			"Preamp: -6.0206 dB\nFilter: ON PK Fc 1000 Hz Gain -3 dB Q 1.0\n");
		const std::wstring configB = writeConfig(harness, L"double-planar-b-" + suffix + L".txt",
			"Preamp: -12 dB\nFilter: ON PK Fc 1000 Hz Gain 2 dB Q 0.8\n");
		FilterEngine interleavedEngine;
		FilterEngine planarEngine;
		initializeEngine(interleavedEngine, sampleRate, channels, frames, configA);
		initializeEngine(planarEngine, sampleRate, channels, frames, configA);

		const auto processAndCompare = [&](unsigned block, const std::string& phase) {
			std::vector<double> interleavedInput(static_cast<size_t>(channels) * frames);
			std::vector<double> interleavedOutput(interleavedInput.size(), -9.0);
			// Channel-major storage, one plane after the other, as the ASIO
			// stream processors lay their planes out.
			std::vector<double> planarInput(interleavedInput.size());
			std::vector<double> planarOutput(interleavedInput.size(), -9.0);
			std::vector<double*> inputPlanes(channels);
			std::vector<double*> outputPlanes(channels);
			for (unsigned channel = 0; channel < channels; ++channel)
			{
				inputPlanes[channel] = planarInput.data() + static_cast<size_t>(channel) * frames;
				outputPlanes[channel] = planarOutput.data() + static_cast<size_t>(channel) * frames;
				for (unsigned frame = 0; frame < frames; ++frame)
				{
					const int sample = static_cast<int>((block * frames + frame) * channels + channel);
					const double value = static_cast<double>(sample % 61 - 30) / 64.0;
					interleavedInput[static_cast<size_t>(frame) * channels + channel] = value;
					planarInput[static_cast<size_t>(channel) * frames + frame] = value;
				}
			}
			interleavedEngine.process(interleavedOutput.data(), interleavedInput.data(), frames);
			planarEngine.process(outputPlanes.data(), inputPlanes.data(), frames);
			bool identical = true;
			for (unsigned channel = 0; channel < channels; ++channel)
			{
				for (unsigned frame = 0; frame < frames; ++frame)
				{
					identical = identical && planarOutput[static_cast<size_t>(channel) * frames + frame]
						== interleavedOutput[static_cast<size_t>(frame) * channels + channel];
				}
			}
			harness.expect(identical, phase + " is bit-identical for " + std::to_string(channels) + " channels");
		};

		processAndCompare(0, "the initial configuration");
		harness.require(interleavedEngine.loadConfig(configB), "the interleaved engine loads its replacement configuration");
		harness.require(planarEngine.loadConfig(configB), "the planar engine loads its replacement configuration");
		processAndCompare(1, "the configuration crossfade");
		processAndCompare(2, "the settled replacement configuration");
	}
}

// A reload is one transaction: filters may have been constructed and
// initialized, but the active configuration must not change unless the final
// FilterConfiguration allocation also succeeds. This injects failure at that
// exact allocation (one PreampFilter allocation succeeds first).
TEST_CASE(EngineOrchestrationTests, testFailedConfigLoadKeepsActiveConfiguration)
{
	std::wstring configA = writeConfig(harness, L"transaction_a.txt", "Preamp: -6.0206 dB\n");
	std::wstring configB = writeConfig(harness, L"transaction_b.txt", "Preamp: -20 dB\n");

	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, configA);
	std::vector<float> before = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(before[0], 0.5f, 1e-3f, "transaction test did not establish config A");

	AlignedMemory::failAllocationAfterForTesting(1);
	bool loaded = engine.loadConfig(configB);
	AlignedMemory::resetAllocationFailureForTesting();
	harness.expectFalse(loaded, "reload reported success after injected FilterConfiguration allocation failure");

	std::vector<float> after = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(after[0], 0.5f, 1e-3f,
		"failed reload replaced or damaged the active configuration");
}

TEST_CASE(EngineOrchestrationTests, testLockedRootConfigurationKeepsTheRunningConfiguration)
{
	const std::wstring good = writeConfig(harness, L"root-open-good.txt", "Preamp: -6.0206 dB\n");
	const std::wstring locked = writeConfig(harness, L"root-open-locked.txt", "Preamp: -20 dB\n");
	ImmediateRetryPolicy retryPolicy;
	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, good);
	processDcBlock(engine, 0.0f, 0.0f, 480);

	winutil::UniqueHandle lock(CreateFileW(locked.c_str(), GENERIC_READ, 0, nullptr,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
	harness.require(static_cast<bool>(lock), "the root configuration is held without sharing");
	engine.setConfigReadRetryPolicyForTesting(100, &retryPolicy);

	harness.expectFalse(engine.loadConfig(locked),
		"a root configuration blocked by sharing reports that the load failed");
	harness.expectEqual(retryPolicy.elapsedMilliseconds, ULONGLONG(100),
		"the locked-root test reaches the injected retry deadline without sleeping");
	const std::vector<float> after = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(after[(size_t)478 * 2], 0.5f, 1e-3f,
		"a root configuration blocked by sharing leaves the running configuration active");
}

TEST_CASE(EngineOrchestrationTests, testMissingRootConfigurationPublishesAnEmptyConfiguration)
{
	const std::wstring good = writeConfig(harness, L"root-missing-good.txt", "Preamp: -6.0206 dB\n");
	const std::wstring missing = testDirectory() + L"\\root-does-not-exist.txt";
	DeleteFileW(missing.c_str());
	ImmediateRetryPolicy retryPolicy;
	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, good);
	processDcBlock(engine, 0.0f, 0.0f, 480);
	engine.setConfigReadRetryPolicyForTesting(100, &retryPolicy);

	harness.expect(engine.loadConfig(missing),
		"a missing root configuration still loads as an empty configuration");
	const std::vector<float> after = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(after[(size_t)478 * 2], 1.0f, 1e-3f,
		"a missing root configuration passes the signal through unprocessed");
}

TEST_CASE(EngineOrchestrationTests, testSendReceiverAttachFailureDoesNotFailConfigurationLoad)
{
	using namespace eapo::ipc::send;
	const std::wstring receiverGuid = L"{22222222-2222-2222-2222-222222222222}";
	const std::wstring sendPrefix = L"Local\\EAPOTest." + std::to_wstring(GetCurrentProcessId())
		+ L".attach-failure.Send.";
	const std::wstring configPath = writeConfig(harness, L"send-attach-failure.txt", "# empty\n");
	FilterEngine engine;
	EngineSetup setup = testEngineSetup(48000, 2, 2, 480, configPath);
	setup.host = EngineHost::Apo;
	setup.deviceGuid = receiverGuid;
	setup.sendNamePrefix = sendPrefix;
	setup.resampleReceived = true;
	engine.initialize(setup);
	processDcBlock(engine, 0.0f, 0.0f, 480);

	SendRingWin32 ring(mappingName(sendPrefix, receiverGuid), eventName(sendPrefix, receiverGuid));
	auto* header = static_cast<Header*>(ring.region());
	harness.require(header != nullptr, "the receiver attach-failure ring is mapped");
	LARGE_INTEGER frequency = {};
	harness.require(QueryPerformanceFrequency(&frequency) != FALSE,
		"the receiver attach-failure ring has a QPC frequency");
	header->magic = static_cast<LONG>(magic);
	header->version = static_cast<LONG>(layoutVersion);
	header->generation = 1;
	header->senderId = 1;
	header->sampleRate = (std::numeric_limits<double>::denorm_min)();
	header->channelCount = 1;
	header->capacity = static_cast<LONG>(capacityFrames);
	header->delayFrames = 960;
	header->senderMaxFrameCount = 480;
	header->mixMode = static_cast<LONG>(MixMode::Mix);
	header->qpcFrequency = frequency.QuadPart;
	std::wmemcpy(header->targetNames[0], L"L", 2);
	header->state = static_cast<LONG>(State::Ready);

	harness.expect(engine.loadConfig(configPath),
		"a Send receiver attachment failure does not fail the configuration load");
	const std::vector<float> after = processDcBlock(engine, 1.0f, 2.0f, 480);
	harness.expectNear(after[(size_t)478 * 2], 1.0f, 1e-6f,
		"a failed Send receiver attachment leaves the left input unchanged");
	harness.expectNear(after[(size_t)478 * 2 + 1], 2.0f, 1e-6f,
		"a failed Send receiver attachment leaves the right input unchanged");
}

// Audit #467 TD-27: exercise the production watcher mode while process() runs.
// Every older engine test supplied customPath, which disables this thread.
TEST_CASE(EngineOrchestrationTests, testConfigWatcherReloadsWhileAudioIsProcessing)
{
	const std::wstring configDirectory = testSubdirectory(L"live-config-watch");
	const std::wstring configPath = writeConfig(harness,
		L"live-config-watch\\config.txt", "Preamp: -6.0206 dB\n");

	test::FakeRegistry registry;
	registry.seedString(APP_REGPATH, L"ConfigPath", configDirectory);

	FilterEngine engine;
	EngineSetup setup = testEngineSetup(100, 2, 2, 8, L"");
	setup.registry = &registry;
	engine.initialize(setup);

	std::atomic<bool> stopProcessing = false;
	std::atomic<float> observedLevel = -1.0f;
	std::thread processThread([&] {
		std::array<float, 16> input;
		std::array<float, 16> output;
		input.fill(1.0f);
		while (!stopProcessing.load(std::memory_order_acquire))
		{
			engine.process(output.data(), input.data(), 8);
			observedLevel.store(output[0], std::memory_order_release);
			std::this_thread::yield();
		}
	});

	auto waitForLevel = [&](float expected) {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (std::chrono::steady_clock::now() < deadline)
		{
			if (test::nearlyEqual(observedLevel.load(std::memory_order_acquire), expected, 1e-3))
				return true;
			std::this_thread::yield();
		}
		return test::nearlyEqual(observedLevel.load(std::memory_order_acquire), expected, 1e-3);
	};
	auto replaceConfig = [&](const std::wstring& stagingName, const std::string& content) {
		const std::wstring stagingPath = writeConfig(harness, stagingName, content);
		return MoveFileExW(stagingPath.c_str(), configPath.c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
	};

	const bool initialObserved = waitForLevel(0.5f);
	harness.expect(initialObserved,
		"processing reaches the configuration loaded through registry ConfigPath");

	const bool firstRewrite = replaceConfig(L"live-watch-stage-a.txt", "Preamp: -20 dB\n");
	harness.expect(firstRewrite, "the first watched config rewrite succeeds");
	const bool firstReload = firstRewrite && waitForLevel(0.1f);
	harness.expect(firstReload,
		"the watcher applies the first config rewrite while process() runs before the deadline");

	const bool secondRewrite = replaceConfig(L"live-watch-stage-b.txt", "Preamp: -6.0206 dB\n");
	harness.expect(secondRewrite, "the second watched config rewrite succeeds");
	const bool secondReload = secondRewrite && waitForLevel(0.5f);
	harness.expect(secondReload,
		"the watcher applies the second config rewrite while process() runs before the deadline");

	stopProcessing.store(true, std::memory_order_release);
	processThread.join();
}

TEST_CASE(EngineOrchestrationTests, testConfigWatcherBackoffAndPathRefresh)
{
	const std::wstring firstDirectory = testSubdirectory(L"watch-a");
	const std::wstring secondDirectory = testSubdirectory(L"watch-b");

	std::atomic<int> selectedPath = 0;
	std::atomic<int> snapshotCount = 0;
	std::atomic<int> callbackCount = 0;
	Win32Event shutdown(true, false);
	Win32Event changed(true, false);
	ConfigWatcher watcher(
		shutdown.get(),
		[&] {
			++snapshotCount;
			ConfigWatcher::Snapshot snapshot;
			if (selectedPath == 0)
				snapshot.directory = testDirectory() + L"\\missing-watch";
			else if (selectedPath == 1)
				snapshot.directory = firstDirectory;
			else
				snapshot.directory = secondDirectory;
			return snapshot;
		},
		[&] {
			++callbackCount;
			changed.set();
			return true;
		},
		20);
	std::thread worker([&] { watcher.run(); });

	const bool observedBackoffTicks = waitForCondition(
		[&] {return snapshotCount.load() >= 3;}, std::chrono::milliseconds(500));
	harness.expect(observedBackoffTicks,
		"unavailable config watch keeps retrying at the configured interval");
	// Audit #250 F054: the bound catches a hot loop rather than pinning a wall
	// clock delay. Reaching three snapshot passes is the synchronization point.
	harness.expect(snapshotCount.load() < 50,
		"unavailable config watch uses backoff instead of hot-looping");

	auto triggerAndWait = [&](int pathIndex, const std::wstring& directory,
		const char* label) {
		selectedPath = pathIndex;
		changed.reset();
		bool observed = false;
		for (int attempt = 0; attempt < 24 && !observed; ++attempt)
		{
			const std::wstring file = directory + L"\\change-"
				+ std::to_wstring(attempt) + L".txt";
			HANDLE output = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr,
				CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (output != INVALID_HANDLE_VALUE)
				CloseHandle(output);
			observed = WaitForSingleObject(changed.get(), 150) == WAIT_OBJECT_0;
			DeleteFileW(file.c_str());
		}
		harness.expect(observed, label);
	};

	triggerAndWait(1, firstDirectory,
		"watcher recovers when the config directory becomes available");
	triggerAndWait(2, secondDirectory,
		"watcher follows a ConfigPath directory change");

	shutdown.set();
	worker.join();
	RemoveDirectoryW(firstDirectory.c_str());
	RemoveDirectoryW(secondDirectory.c_str());
	harness.expect(callbackCount.load() >= 2,
		"both config directories produced change callbacks");
}

// Audit #348 TD-01: a configuration that reads the registry (readRegString,
// readRegDWORD) makes the watcher arm RegNotifyChangeKeyValue on that key.
// The audit read that closing an armed key signals the event and concluded
// the watcher reloads forever; closing does signal it, but re-arming resets
// it (measured on Windows 11 22621), so it never looped. This pins the
// property either way: no reload without a change, exactly one per change.
// The key lives under the HKCU test sandbox and is removed on every path.
TEST_CASE(EngineOrchestrationTests, testConfigWatcherRegistryKeyIsQuietUntilChanged)
{
	GUID guid = {};
	CoCreateGuid(&guid);
	wchar_t guidText[64] = {};
	StringFromGUID2(guid, guidText, 64);
	const std::wstring subKey = std::wstring(L"Software\\EqualizerAPO-XT-Tests\\") + guidText;
	const std::wstring fullKey = L"HKEY_CURRENT_USER\\" + subKey;

	HKEY created = nullptr;
	if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, 0,
		KEY_SET_VALUE, nullptr, &created, nullptr) != ERROR_SUCCESS)
	{
		harness.expect(false, "could not create the HKCU sandbox key for the registry watch test");
		return;
	}
	RegCloseKey(created);

	std::atomic<int> callbackCount = 0;
	std::atomic<int> snapshotCount = 0;
	Win32Event shutdown(true, false);
	Win32Event changed(true, false);
	ConfigWatcher watcher(
		shutdown.get(),
		[&] {
			++snapshotCount;
			ConfigWatcher::Snapshot snapshot;
			snapshot.registryKeys.push_back(fullKey);
			return snapshot;
		},
		[&] {
			++callbackCount;
			changed.set();
			return true;
		},
		20);
	std::thread worker([&] { watcher.run(); });

	// Three retry passes with no change must stay silent.
	const bool quietPassesCompleted = waitForCondition(
		[&] {return snapshotCount.load() >= 3;}, std::chrono::milliseconds(500));
	harness.expect(quietPassesCompleted,
		"the registry watcher completes three quiet retry passes");
	harness.expect(callbackCount.load() == 0,
		"a watched registry key without changes does not trigger reloads");

	changed.reset();
	const DWORD value = 1;
	RegSetKeyValueW(HKEY_CURRENT_USER, subKey.c_str(), L"Probe", REG_DWORD,
		&value, sizeof(value));
	const bool observed = WaitForSingleObject(changed.get(), 2000) == WAIT_OBJECT_0;
	const int snapshotsAfterChange = snapshotCount.load();
	const bool rearmedPassesCompleted = waitForCondition(
		[&] {return snapshotCount.load() >= snapshotsAfterChange + 3;},
		std::chrono::milliseconds(500));
	harness.expect(observed, "a registry value change triggers a reload");
	harness.expect(rearmedPassesCompleted,
		"the registry watcher stays armed for three passes after the change");
	harness.expect(callbackCount.load() == 1,
		"one registry value change triggers exactly one reload");

	shutdown.set();
	worker.join();
	RegDeleteTreeW(HKEY_CURRENT_USER, subKey.c_str());
	RegDeleteKeyW(HKEY_CURRENT_USER, subKey.c_str());
	// Fails harmlessly while another run's sandbox key still exists.
	RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\EqualizerAPO-XT-Tests");
}
