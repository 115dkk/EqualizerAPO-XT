/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include "EqualizerAPO/ApoFormat.h"
#include "filters/SpatialObjectsFilter.h"
#include "platform/windows/Win32Event.h"
#include "services/logging/Logging.h"
#include "services/registry/RegistryPaths.h"
#include "Tests/FakeRegistry.h"
#include "spatial/ObjectFeed.h"
#include "EngineOrchestrationTestSupport.h"
#include "SpatialCaptureFixture.h"

namespace
{
	using namespace eapo::spatial;
	constexpr unsigned frames = 480;
	constexpr auto layout = "SpatialObjects: Layout 7.1.4\n";
	constexpr auto downmix = "SpatialObjects: Layout 7.1.4\nCopy: L=L+0.5*C R=R+0.5*C\n";

	struct Render
	{
		spatial_test::Fixture source{{2, 65536}};
		ObjectFeed feed{source.reader};
		std::vector<bool> requests;
		FilterEngine engine;

		explicit Render(const std::string& text, bool attach = true, unsigned rate = 48000)
		{
			if (attach)
				engine.setObjectFeed(&feed);
			initializeEngine(engine, rate, 2, frames, writeConfig(harness, L"spatial-render.txt", text));
			engine.setObjectFeedRequestHandler([this](bool needed) {requests.push_back(needed);});
		}

		void capture(uint32_t type = 2, float x = 0, float z = -1, unsigned count = frames,
			int impulse = -1, spatial_test::Endpoint* other = nullptr)
		{
			auto& endpoint = other ? *other : source.input;
			endpoint.setAudio(1, count, 1);
			auto& audio = endpoint.audio;
			audio.records[0] = {1, count, type, static_cast<uint32_t>(ObjectFlag::PositionValid), x, 0, z};
			std::fill(audio.pcm.begin(), audio.pcm.end(), impulse < 0 ? 1.0f : 0.0f);
			if (impulse >= 0)
				audio.pcm[impulse] = 1.0f;
			harness.require(source.reader.capture(endpoint.endpoint) == CaptureOutcome::Captured, "publish spatial test audio");
		}

		std::vector<float> process(float left = 0, float right = 0)
		{
			feed.advance();
			return processDcBlock(engine, left, right, frames);
		}
	};

	void expectStereo(const std::vector<float>& output, float left, float right)
	{
		for (size_t i = 0; i < output.size(); i += 2)
			harness.require(output[i] == left && output[i + 1] == right, "exact stereo samples throughout the block");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderBedAndDynamic)
{
	Render render(downmix);
	harness.require(render.requests == std::vector<bool>{true}, "the committed layout requests a feed");
	render.feed.grant(0);
	render.capture();
	expectStereo(render.process(), 1, 0);
	harness.require(render.engine.hasStatefulOrTailFilters() && render.feed.stream(0).block.sourceCleared,
		"silent device blocks still render");
	render.capture(1);
	expectStereo(render.process(), 0.5f, 0.5f);
	Render centre(layout);
	centre.feed.grant(0);
	centre.capture(1);
	expectStereo(centre.process(), 0, 0);
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderSilentApoBlock)
{
	Render render(layout);
	apo::BlockFacts facts;
	facts.inputFlags = BUFFER_SILENT;
	facts.inputFormat = facts.outputFormat = apo::SampleFormat::Float32;
	facts.inPlace = true;
	for (unsigned period = 0; period < 3; ++period)
	{
		render.capture();
		render.feed.advance();
		facts.hasSpatialInput = render.feed.mayAddAudio();
		facts.engineHasStatefulOrTailFilters = render.engine.hasStatefulOrTailFilters();
		const auto plan = apo::makeBlockPlan(facts, frames);
		std::vector<float> block(frames * 2, 5.0f);
		const auto result = apo::processBlock(plan, block.data(), block.data(), 2, 2, render.engine, [] {});
		harness.require(result.outputFlags == (period ? BUFFER_VALID : BUFFER_SILENT), "only cleared objects make silence audible");
		expectStereo(block, period ? 1.0f : 0.0f, 0);
	}
	harness.require(render.source.reader.counters().silenced == 2, "the first matching block grants the next two clears");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderPassThroughAndAdd)
{
	Render render(layout);
	expectStereo(render.process(0.125f, -0.375f), 0.125f, -0.375f);
	harness.expectFalse(render.feed.mayAddAudio(), "no objects rendered");
	render.feed.grant(0);
	render.capture();
	expectStereo(render.process(0.125f, -0.375f), 1.125f, -0.375f);
	expectStereo(render.process(0.125f, -0.375f), 0.125f, -0.375f);

	Render detached(std::string(layout) + "Copy: L=L+TFL\n", false);
	detached.feed.grant(0);
	detached.capture();
	expectStereo(detached.process(0.25f, -0.75f), 0.25f, -0.75f);
	harness.require(detached.engine.getObjectFeed() == nullptr, "no feed in analysis");
	detached.engine.setObjectFeed(&detached.feed);
	detached.capture(1u << 9);
	expectStereo(detached.process(0.25f, -0.75f), 1.25f, -0.75f);
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderSelectionAndVirtualChannels)
{
	Render render("Copy: TFL=R OTHER=L\nChannel: L\nSpatialObjects: Layout 7.1.4\n"
		"Preamp: -6.020599913279624 dB\nCopy: L=L+TFL R=R+OTHER\n");
	render.feed.grant(0);
	render.capture(1u << 9);
	expectStereo(render.process(0.5f, 0.125f), 1.375f, 0.625f);
	render.capture(4);
	expectStereo(render.process(0.5f, 0.125f), 0.375f, 1.625f);
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderMotionAndReuse)
{
	Render render("SpatialObjects: Layout 7.1.4\nCopy: L=SL R=SR\n");
	render.feed.grant(0);
	render.capture(1, -1, 0);
	expectStereo(render.process(), 1, 0);
	render.capture(1, 1, 0);
	const auto moving = render.process();
	for (unsigned i = 0; i < frames; ++i)
	{
		const double weight = double(i + 1) / frames;
		harness.expectNear(moving[2 * i], 1.0 - weight, 1e-6, "left ramps down from the previous period");
		harness.expectNear(moving[2 * i + 1], weight, 1e-6, "right ramps up from the previous period");
	}
	for (unsigned i = 0; i < ObjectFeed::idlePeriods; ++i)
		render.process();
	harness.require(!render.source.reader.bound(0), "old endpoint released");
	spatial_test::Endpoint other(render.source.base);
	render.feed.grant(0);
	render.capture(1, -1, 0, frames, -1, &other);
	expectStereo(render.process(), 1, 0);
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderFormatMismatch)
{
	for (unsigned rate : {48000u, 44100u})
	{
		Render render(layout, true, rate);
		render.capture(2, 0, -1, rate == 48000 ? 240 : frames);
		expectStereo(render.process(0.25f, 0.5f), 0.25f, 0.5f);
		harness.expectFalse(render.feed.stream(0).block.sourceCleared, "the system owns the mismatched block");

		// Inspect a second renderer on exactly the same snapshot. FilterEngine
		// keeps its active configuration private to the processing thread.
		SpatialObjectsCommand command;
		harness.require(SpatialObjectsCommand::parse(L"SpatialObjects", L"Layout 7.1.4", command), "parse diagnostic renderer");
		SpatialObjectsFilter filter(&render.engine, std::move(command));
		const auto names = filter.initialize(static_cast<float>(rate), frames, {L"L", L"R"});
		std::vector<double> data(names.size() * frames);
		std::vector<double*> planes(names.size());
		for (size_t c = 0; c < names.size(); ++c)
			planes[c] = data.data() + c * frames;
		filter.process(planes.data(), nullptr, frames);
		harness.require(filter.counters().formatMismatch == 1 && !filter.counters().lostCleared && !filter.counters().mixedBlocks,
			"count exactly one mismatched stream");
		render.capture();
		render.feed.advance();
		harness.require(!render.feed.stream(0).block.sourceCleared, "neither renderer granted a mismatched stream");
		filter.process(planes.data(), nullptr, frames);
		if (rate == 48000)
		{
			render.capture(1u << 22);
			render.feed.advance();
			filter.process(planes.data(), nullptr, frames);
			const auto counts = filter.counters();
			harness.require(counts.mixedBlocks == 1 && counts.mixer.unroutedStatic == 1, "publish mixer diagnostics");
			for (unsigned i = 0; i <= ObjectFeed::clearAhead; ++i)
			{
				render.capture(2, 0, -1, 240);
				render.feed.advance();
				filter.process(planes.data(), nullptr, frames);
				harness.require(render.feed.stream(0).block.sourceCleared == (i < ObjectFeed::clearAhead),
					"a format change cannot renew the old grant");
			}
			const auto changed = filter.counters();
			harness.require(changed.mixedBlocks == 1 && changed.formatMismatch == ObjectFeed::clearAhead + 2
				&& changed.lostCleared == ObjectFeed::clearAhead, "count only cleared mismatches as lost");
		}
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderSystemBlocks)
{
	Render render(layout);
	for (unsigned i = 0; i < 4; ++i)
	{
		render.source.reader.revokeClear();
		render.capture();
		expectStereo(render.process(0.25f, -0.5f), 0.25f, -0.5f);
		harness.require(!render.feed.stream(0).block.sourceCleared && render.source.input.audio.pcm.front() == 1,
			"the system plays every unmarked block exactly once");
	}
	render.capture();
	harness.require(render.source.input.audio.pcm.front() == 0, "an unmarked match still grants");
	expectStereo(render.process(), 1, 0);
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderIndependentGrants)
{
	Render render(layout);
	spatial_test::Endpoint other(render.source.base);
	for (unsigned i = 0; i < 5; ++i)
	{
		render.capture();
		render.capture(4, 0, -1, 240, -1, &other);
		harness.require(render.source.input.audio.pcm == std::vector<float>(frames, i ? 0.0f : 1.0f)
			&& other.audio.pcm == std::vector<float>(240, 1.0f), "only the matching stream has its source cleared");
		expectStereo(render.process(), i ? 1.0f : 0.0f, 0);
		harness.require(render.feed.stream(0).block.sourceCleared == (i != 0)
			&& render.feed.stream(1).present && !render.feed.stream(1).block.sourceCleared, "marks are per stream");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderStoppedConsumer)
{
	Render render(layout);
	render.capture();
	expectStereo(render.process(), 0, 0);
	render.capture();
	expectStereo(render.process(), 1, 0);
	for (unsigned i = 0; i < ObjectFeed::clearAhead + 4; ++i)
	{
		render.capture();
		harness.require(render.source.input.audio.pcm.front() == (i < ObjectFeed::clearAhead ? 0 : 1),
			"clearing stops when the last grant is exhausted");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderWatcherRetry)
{
	const auto directory = testSubdirectory(L"spatial-retry");
	writeConfig(harness, L"spatial-retry\\config.txt", layout);
	test::FakeRegistry registry;
	registry.seedString(APP_REGPATH, L"ConfigPath", directory);
	auto setup = testEngineSetup(48000, 2, 2, frames, L"");
	setup.registry = &registry;
	Win32Event retried(true, false);
	FilterEngine engine;
	engine.initialize(setup);
	const auto initial = std::this_thread::get_id();
	engine.setObjectFeedRequestHandler([&retried, initial](bool needed) {
		if (needed && std::this_thread::get_id() != initial)
			retried.set();
	});
	harness.require(Win32Event::waitOne(retried.get(), 20'000) == WAIT_OBJECT_0,
		"the watcher repeats a feed request without a config edit or an audio callback");
	engine.setObjectFeedRequestHandler({});
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderCrossfade)
{
	Render render(layout);
	render.feed.grant(0);
	render.capture();
	expectStereo(render.process(), 1, 0);
	const auto path = writeConfig(harness, L"spatial-swap.txt", std::string(layout) + "Copy: L=0.25*L\n");
	harness.require(render.engine.loadConfig(path), "queue another spatial configuration");
	render.capture();
	const auto block = render.process();
	for (unsigned i = 0; i < frames; ++i)
	{
		const double weight = 0.5 * (1 - std::cos(std::numbers::pi * i / render.engine.getTransitionLength()));
		harness.expectNear(block[2 * i], (1 - weight) + 0.25 * weight, 1e-6, "both renderers see the same object");
		harness.require(block[2 * i + 1] == 0, "no crossfeed on the right");
	}
	harness.require(render.feed.counters().exposed == 2, "one view per period");
	render.capture();
	expectStereo(render.process(), 0.25f, 0);
	harness.require(render.engine.loadConfig(writeConfig(harness, L"spatial-remove.txt", "Preamp: 0 dB\n")), "remove renderer");
	harness.require(render.requests == std::vector<bool>({true, true, false}), "each commit reports its own feed requirement");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderRefusals)
{
	FILE* log = nullptr;
	harness.require(tmpfile_s(&log) == 0 && log, "capture spatial parse errors");
	Logging::useStream(log, true, true, false);
	Render render("SpatialObjects: Layout unknown\nSpatialObjects: Speakers L bad 0 R 30 0 C 0 0 LFE 0 0\n"
		"SpatialObjects: Speakers L -30 0 R 30 0 l 0 0 LFE 0 0\nSpatialObjects: Layout 5.1 LowFrequency 1.5\n"
		"SpatialObjects: Speakers L -30 0 R 30 0 C 0 0\nSpatialObjects: Layout 7.1 Gain 20000 dB\n");
	Logging::useStream(stderr, false, false, false);
	std::rewind(log);
	std::wstring messages;
	wchar_t buffer[1024];
	while (std::fgetws(buffer, 1024, log))
		messages += buffer;
	std::fclose(log);
	for (const auto* reason : {L"Unknown spatial layout", L"Invalid speaker angle", L"Duplicate speaker", L"LowFrequency must be",
		L"4 to 32 speakers", L"gain out of range"})
		harness.require(messages.find(reason) != std::wstring::npos, "log names the rejected parameter");
	render.feed.grant(0);
	render.capture();
	expectStereo(render.process(0.125f, -0.375f), 0.125f, -0.375f);
	harness.require(render.requests == std::vector<bool>{false} && !render.engine.hasStatefulOrTailFilters(), "no renderer created");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderLatencyAndTail)
{
	for (bool enabled : {false, true})
	{
		Render render(enabled ? "SpatialObjects: Layout 7.1.4 LowFrequency 0.5\n" : layout);
		render.feed.grant(0);
		render.capture(2, 0, -1, frames, 0);
		const auto impulse = render.process();
		harness.require(render.engine.getRealLatencyByChannel() == std::vector<unsigned>{0, 0}, "no per-channel fixed latency");
		for (unsigned i = 0; i < frames; ++i)
			harness.require(impulse[2 * i] == (i == 0 ? 1 : 0) && impulse[2 * i + 1] == 0, "bed impulse at frame zero");

		// Pan between L and C so both correction buses contribute. Moving the
		// impulse to the last frame must leave the same response across blocks.
		render.capture(1, -0.25f, -1, frames, 0);
		const auto response = render.process();
		harness.require(response[0] > 0 && (response[2] != 0) == enabled, "panned impulse starts now, with an optional FIR tail");
		render.capture(1, -0.25f, -1, frames, frames - 1);
		const auto last = render.process();
		harness.require(last[2 * (frames - 1)] == response[0], "direct signal stays in its input block");
		const auto tail = render.process();
		harness.require(render.feed.mayAddAudio() == enabled, "inspect silent APO output only while a tail is pending");
		for (unsigned i = 0; i < frames; ++i)
			harness.require(tail[2 * i] == (i < 128 ? response[2 * (i + 1)] : 0), "drain only the 128 correction frames");
		expectStereo(render.process(), 0, 0);
		harness.expectFalse(render.feed.mayAddAudio(), "the previous block drained the tail");
	}
	Render delayed("Channel: L\nDelay: 200 samples\nSpatialObjects: Layout 5.1 LowFrequency 1\n");
	delayed.process();
	harness.require(delayed.engine.getRealLatencyByChannel() == std::vector<unsigned>{200, 0}, "preserve existing channel delays");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderLayoutsAndGain)
{
	for (const auto* name : {"5.1", "7.1", "5.1.4", "7.1.4", "9.1.6"})
	{
		Render render(std::string("SpatialObjects: lAyOuT ") + name + "\n");
		render.feed.grant(0);
		render.capture();
		expectStereo(render.process(), 1, 0);
	}
	Render render("SpatialObjects: speakers l -30 0 R 30 0 C 0 0 LFE 0 0 SL -110 0 SR 110 0 "
		"GaIn -6.020599913279624 DB BED 6.020599913279624dB objects -6.020599913279624 dB lowfrequency 0\n"
		"Copy: L=L+C\n");
	render.feed.grant(0);
	render.capture();
	expectStereo(render.process(), 1, 0);
	render.capture(1);
	expectStereo(render.process(), 0.25f, 0);
}
