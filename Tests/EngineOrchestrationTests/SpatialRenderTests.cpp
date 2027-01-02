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
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "asio/RateConverter.h"
#include "EqualizerAPO/ApoFormat.h"
#include "filters/SpatialObjectsFilter.h"
#include "filters/ConfigReaders.h"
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

		explicit Render(const std::string& text, bool attach = true, unsigned rate = 48000, unsigned period = frames)
		{
			if (attach)
				engine.setObjectFeed(&feed);
			initializeEngine(engine, rate, 2, period, writeConfig(harness, L"spatial-render.txt", text));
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
			return processDcBlock(engine, left, right, engine.getMaxFrameCount());
		}
	};

	// FilterEngine keeps its active configuration private to the processing
	// thread. Inspect a second renderer on exactly the same snapshot.
	struct DiagnosticRender
	{
		static SpatialObjectsCommand command()
		{
			SpatialObjectsCommand result;
			std::wstring error;
			harness.require(SpatialObjectsCommand::parse(L"SpatialObjects", L"Layout 7.1.4", result, error), "parse diagnostic renderer");
			return result;
		}

		SpatialObjectsFilter filter;
		std::vector<double> data;
		std::vector<double*> planes;

		DiagnosticRender(FilterEngine& engine, float rate, unsigned period)
			: filter(&engine, command())
		{
			const auto names = filter.initialize(rate, period, {L"L", L"R"});
			data.resize(names.size() * period);
			for (size_t c = 0; c < names.size(); ++c)
				planes.push_back(data.data() + c * period);
		}

		void process(unsigned count)
		{
			filter.process(planes.data(), nullptr, count);
		}
	};

	// SpatialProbe: stereo bed and two moving objects on opposite sides.
	void captureProbe(ObjectCapture& reader, spatial_test::Endpoint& endpoint, unsigned period)
	{
		endpoint.setAudio(4, frames, 1);
		auto& audio = endpoint.audio;
		constexpr double turn = 2 * std::numbers::pi;
		const unsigned start = period * frames;
		for (unsigned k = 0; k < 4; ++k)
		{
			if (k >= 2)
			{
				const double angle = turn * (start / 192000.0 + (k - 2) / 2.0);
				audio.records[k] = {k + 1, frames, 1, 4, static_cast<float>(std::sin(angle)), 0,
					static_cast<float>(-std::cos(angle))};
			}
			const double step = turn * (k < 2 ? 220 : 330 * (k - 1)) / 48000;
			for (unsigned f = 0; f < frames; ++f)
				audio.pcm[k * frames + f] = static_cast<float>((k < 2 ? 0.05 : 0.1) * std::sin(step * (start + f)));
		}
		harness.require(reader.capture(endpoint.endpoint) == CaptureOutcome::Captured, "capture probe block");
	}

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

TEST_CASE(EngineOrchestrationTests, testSpatialRenderRepeatedLocks)
{
	const auto path = writeConfig(harness, L"spatial-locks.txt", "SpatialObjects: Layout 7.1.4\n"
		"Copy: L=L+0.707*C+0.707*SL+0.5*RL+0.5*TFL+0.5*TRL R=R+0.707*C+0.707*SR+0.5*RR+0.5*TFR+0.5*TRR\n");
	for (bool reuse : {false, true})
	{
		spatial_test::Fixture source(ObjectCaptureOptions{});
		ObjectFeed feed(source.reader);
		FilterEngine engine;
		std::array<std::optional<spatial_test::Endpoint>, 2> endpoints;
		for (unsigned session = 0; session < 3; ++session)
		{
			auto& endpoint = endpoints[reuse ? 0 : session % 2].emplace(source.base);
			initializeEngine(engine, 48000, 2, frames, path);
			bool claimed = false;
			engine.setObjectFeedRequestHandler([&](bool needed) {
				harness.require(needed && !claimed, "one consumer request at lock");
				if (session)
					harness.require(source.reader.releaseStreams(), "reacquire the inactive tap");
				source.reader.revokeClear();
				feed.resetConsumer();
				claimed = true;
			});
			harness.require(claimed && !engine.getObjectFeed(), "attach the feed only inside a callback");
			const unsigned periods = session == 0 ? 800 : 1200;
			const unsigned firstMixed = session == 2 ? 3 : 2;
			const auto before = source.reader.counters();
			const auto feedBefore = feed.counters();
			for (unsigned period = 0; period < periods; ++period)
			{
				if (session != 2 && period)
					captureProbe(source.reader, endpoint, period - 1);
				feed.advance();
				// A publication after advance belongs to the next snapshot. The
				// first grant also arrives one capture later in this ordering.
				if (session == 2 && period + 1 < periods)
					captureProbe(source.reader, endpoint, period);
				engine.setObjectFeed(&feed);
				apo::BlockFacts facts;
				facts.inputFlags = BUFFER_SILENT;
				facts.inputFormat = facts.outputFormat = apo::SampleFormat::Float32;
				facts.inPlace = true;
				facts.hasSpatialInput = feed.mayAddAudio();
				facts.engineHasStatefulOrTailFilters = engine.hasStatefulOrTailFilters();
				std::array<float, frames * 2> output{};
				const auto result = apo::processBlock(apo::makeBlockPlan(facts, frames), output.data(), output.data(),
					2, 2, engine, [] {});
				engine.setObjectFeed(nullptr);
				if (period >= firstMixed)
					harness.require(feed.stream(0).rendered && result.outputFlags == BUFFER_VALID
						&& *std::max_element(output.begin(), output.end()) > 0.04f, "every cleared period reaches stereo output");
				else
					harness.require(!feed.stream(0).rendered && result.outputFlags == BUFFER_SILENT, "no duplicate before takeover");
			}
			const auto after = source.reader.counters();
			const auto feedAfter = feed.counters();
			harness.require(after.captured - before.captured == periods - 1 && after.silenced - before.silenced == periods - firstMixed
				&& feedAfter.advances - feedBefore.advances == periods && feedAfter.exposed - feedBefore.exposed == periods - 1
				&& feedAfter.underruns == feedBefore.underruns && !feedAfter.dropped && !feedAfter.lateCleared,
				"one exposure per capture with no underruns or drops within the lock");
			engine.setObjectFeedRequestHandler({});
			source.reader.revokeClear(true);
			if (session == 1)
				for (unsigned i = 0; i < ObjectFeed::idlePeriods; ++i)
					feed.advance();
		}
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderNoPeriod)
{
	Render render(downmix);
	render.capture();
	render.process();
	const auto callback = [&](APO_BUFFER_FLAGS flags, unsigned count) {
		const bool admitted = apo::acceptsSpatialPeriod(flags, count, render.engine.getMaxFrameCount());
		if (admitted)
			render.feed.advance();
		render.engine.setObjectFeed(admitted ? &render.feed : nullptr);
		apo::BlockFacts facts;
		facts.inputFlags = flags;
		facts.inputFormat = facts.outputFormat = apo::SampleFormat::Float32;
		facts.inPlace = true;
		facts.hasSpatialInput = admitted && render.feed.mayAddAudio();
		std::vector<float> audio((std::max)(count, 1u) * 2);
		apo::processBlock(apo::makeBlockPlan(facts, count), audio.data(), audio.data(), 2, 2, render.engine, [] {});
		return audio;
	};
	for (unsigned count : {frames, 0u, frames + 1})
	{
		render.capture();
		harness.require(!render.source.input.audio.pcm.front(), "capture has handed the block to the renderer");
		callback(count == frames ? BUFFER_INVALID : BUFFER_SILENT, count);
		const auto audio = callback(BUFFER_SILENT, frames);
		harness.require(audio.front() == 1, "a callback without an engine period must not discard cleared audio");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderChangedObjectLengths)
{
	Render render(downmix);
	render.capture();
	render.process();
	render.capture(2, 0, -1, frames / 2);
	render.process();
	harness.require(render.source.input.audio.pcm.front() == 1 && !render.feed.stream(0).block.sourceCleared,
		"a 480-frame grant must not erase a 240-frame source the renderer cannot mix");
	render.capture();
	expectStereo(render.process(), 0, 0);
	harness.require(!render.feed.stream(0).block.sourceCleared, "the old grant expires on mismatch");
	auto& endpoint = render.source.input;
	endpoint.setAudio(2, frames, 1);
	endpoint.audio.records[1].frames = 0;
	harness.require(render.source.capture() == CaptureOutcome::Captured, "capture mixed lengths");
	render.process();
	harness.require(!render.feed.stream(0).block.sourceCleared && endpoint.audio.pcm.front() == 2,
		"a zero-length plane leaves the whole packet with the system");
	render.capture();
	expectStereo(render.process(), 0, 0);
	render.capture();
	expectStereo(render.process(), 1, 0);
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

TEST_CASE(EngineOrchestrationTests, testSpatialRenderDeviceRates)
{
	for (unsigned rate : {44100u, 88200u, 96000u, 176400u, 192000u, 32000u, 352800u, 384000u})
	{
		const unsigned period = rate / 100;
		Render render(downmix, true, rate, period);
		DiagnosticRender diagnostic(render.engine, static_cast<float>(rate), period);
		for (unsigned i = 0; i < 4; ++i)
		{
			render.capture(1);
			const auto block = render.process(0.125f, -0.375f);
			const auto& view = render.feed.stream(0);
			harness.require(view.block.sourceCleared == (i != 0) && render.source.input.audio.pcm.front() == (i ? 0 : 1),
				"the first matched device period grants subsequent 480-frame captures");
			harness.require(view.rendered == (i != 0) && !view.formatMismatch, "render each cleared block at the device rate");
			if (!i)
				expectStereo(block, 0.125f, -0.375f);
			else if (i >= 2)
			{
				for (unsigned f = 0; f < period; ++f)
				{
					harness.expectNear(block[2 * f], 0.625, 1e-6, "settled centre object adds 0.5 to left");
					harness.expectNear(block[2 * f + 1], 0.125, 1e-6, "settled centre object adds 0.5 to right");
				}
			}
			diagnostic.process(period);
			const auto counts = diagnostic.filter.counters();
			harness.require(counts.mixedBlocks == i && !counts.formatMismatch && !counts.lostCleared,
				"one mix per cleared period at the device rate");
		}
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderConvertedImpulse)
{
	constexpr int k = 73;
	for (unsigned rate : {44100u, 96000u})
	{
		const unsigned period = rate / 100;
		Render render(layout, true, rate, period);
		DiagnosticRender diagnostic(render.engine, static_cast<float>(rate), period);
		eapo::asio::RateConverter reference;
		reference.prepare(1, 48000, rate, frames);
		const double delay = diagnostic.filter.objectDelaySeconds();
		harness.require(delay == reference.delaySeconds(), "object delay is the conversion kernel delay");
		render.capture();
		render.process();
		render.capture(2, 0, -1, frames, k);
		const auto impulse = render.process(0, 0.25f);
		unsigned peak = 0;
		for (unsigned i = 0; i < period; ++i)
		{
			if (std::abs(impulse[2 * i]) > std::abs(impulse[2 * peak]))
				peak = i;
			harness.require(impulse[2 * i + 1] == 0.25f, "ordinary sound passes through without conversion");
		}
		const double expected = std::round((k + reference.delayInputFrames()) * rate / 48000);
		std::printf("SpatialObjects %u Hz: delaySeconds=%.17g, peak=%u, expected=%.0f\n", rate, delay, peak, expected);
		harness.require(impulse[2 * peak] > 0.5f && std::abs(peak - expected) <= 1, "converted impulse at the reported delay");
		harness.require(render.engine.getRealLatencyByChannel() == std::vector<unsigned>{0, 0}, "no delay on through channels");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderConvertedTail)
{
	// Short periods distinguish the two FIR histories and exercise more than one drain callback.
	constexpr unsigned count = 64;
	eapo::asio::RateConverter reference;
	reference.prepare(1, 48000, 96000, count);
	for (bool enabled : {false, true})
	{
		Render render(enabled ? "SpatialObjects: Layout 7.1.4 LowFrequency 0.5\n" : layout, true, 96000, count * 2);
		render.feed.grant(0);
		render.capture(1, -0.25f, -1, count, count - 1);
		render.process();
		const unsigned tail = reference.tapsPerPhase() - 1 + (enabled ? LowFrequencyNormalizer::taps - 1 : 0);
		for (unsigned n = 0; n < tail; n += count)
		{
			const auto block = render.process();
			harness.require(render.feed.mayAddAudio(), "inspect every silent device period with object history");
			harness.require(std::any_of(block.begin(), block.end(), [](float x) {return x != 0;}),
				"the converted impulse continues into the drain period");
		}
		expectStereo(render.process(0.25f, -0.125f), 0.25f, -0.125f);
		harness.expectFalse(render.feed.mayAddAudio(), "no pending tail after both histories drain");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderInterruptedTail)
{
	Render render("SpatialObjects: Layout 7.1.4 LowFrequency 0.5\n", true, 96000, 960);
	render.feed.grant(0);
	render.capture(1, -0.25f, -1, frames, frames - 1);
	render.process();
	render.feed.advance();
	expectStereo(processDcBlock(render.engine, 0, 0, 959), 0, 0);
	expectStereo(render.process(), 0, 0);
	harness.expectFalse(render.feed.mayAddAudio(), "a fractional period discards both histories");
	render.capture(4);
	const auto next = render.process();
	harness.require(render.feed.stream(0).rendered, "resume rendering on the next exact period");
	for (unsigned i = 0; i < 960; ++i)
		harness.require(next[2 * i] == 0, "no left impulse reappears when the right bed resumes");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderUnsupportedRate)
{
	Render render(layout);
	for (float rate : {44100.5f, 48001.0f, 4000.0f})
	{
		// The last rate would need more than maxFramesPerBlock at this device period.
		DiagnosticRender diagnostic(render.engine, rate, frames);
		render.capture();
		render.feed.advance();
		diagnostic.process(frames);
		harness.require(diagnostic.filter.objectDelaySeconds() == 0 && diagnostic.filter.counters().formatMismatch == 1
			&& !render.feed.stream(0).block.sourceCleared, "unsupported conversion leaves sound with Windows");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialFeedLastMismatch)
{
	spatial_test::Fixture source;
	ObjectFeed feed(source.reader);
	feed.noteFormatMismatch(0, 480, 441);
	feed.noteFormatMismatch(0, 240, 960);
	const auto last = feed.lastMismatch();
	harness.require(feed.stream(0).formatMismatch && last.objectFrames == 240 && last.deviceFrames == 960,
		"remember the most recent mismatching object and device frame counts");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRenderFormatMismatch)
{
	for (unsigned rate : {48000u, 44100u, 96000u})
	{
		// At 44.1 kHz a 480-frame callback does not span a whole number of object frames.
		const unsigned period = rate == 96000 ? 960 : frames;
		Render render(layout, true, rate, period);
		render.capture(2, 0, -1, rate == 44100 ? frames : 240);
		expectStereo(render.process(0.25f, 0.5f), 0.25f, 0.5f);
		harness.expectFalse(render.feed.stream(0).block.sourceCleared, "the system owns the mismatched block");
		const auto last = render.feed.lastMismatch();
		harness.require(last.objectFrames == render.feed.stream(0).block.frames && last.deviceFrames == period,
			"log the actual object and device lengths");

		DiagnosticRender diagnostic(render.engine, static_cast<float>(rate), period);
		auto& filter = diagnostic.filter;
		diagnostic.process(period);
		harness.require(filter.counters().formatMismatch == 1 && !filter.counters().lostCleared && !filter.counters().mixedBlocks,
			"count exactly one mismatched stream");
		render.capture();
		render.feed.advance();
		harness.require(!render.feed.stream(0).block.sourceCleared, "neither renderer granted a mismatched stream");
		diagnostic.process(period);
		if (rate == 48000)
		{
			render.capture(1u << 22);
			render.feed.advance();
			diagnostic.process(period);
			const auto counts = filter.counters();
			harness.require(counts.mixedBlocks == 1 && counts.mixer.unroutedStatic == 1, "publish mixer diagnostics");
			for (unsigned i = 0; i <= ObjectFeed::clearAhead; ++i)
			{
				// The packet still matches, but the host changes the callback
				// length after capture. Only an already granted block can be lost.
				render.capture();
				render.feed.advance();
				diagnostic.process(frames / 2);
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

TEST_CASE(EngineOrchestrationTests, testSpatialObjectsRejectsEachGainOutsideTheInclusivePreampRange)
{
	FilterEngine engine;
	std::wstring command = L"SpatialObjects";
	struct InvalidGain
	{
		const wchar_t* option;
		const wchar_t* value;
	};
	// Named members instead of a structured binding, which cppcheck reads as
	// one expression on both sides of the && below.
	for (const InvalidGain& gain : {InvalidGain{L"Gain", L"300"}, InvalidGain{L"Bed", L"-250"},
		InvalidGain{L"Objects", L"201"}})
	{
		std::wstring parameters = std::wstring(L"Layout 7.1 ") + gain.option + L" " + gain.value + L" dB";
		ChannelLine input{L"", command, parameters, {}, {}, &engine};
		const auto result = config::readSpatialObjects(input);
		harness.expectTrue(result.kind == LineOutcome::Kind::Malformed, "out-of-range spatial gain is a line error");
		harness.expectTrue(result.reason.find(gain.option) != std::wstring::npos && result.reason.find(gain.value) != std::wstring::npos,
			"the error identifies the offending gain and value");
	}
	for (const auto* value : {L"+200", L"-200"})
	{
		std::wstring parameters = std::wstring(L"Layout 7.1 Gain ") + value + L" dB Bed " + value + L" dB Objects " + value + L" dB";
		ChannelLine input{L"", command, parameters, {}, {}, &engine};
		const auto result = config::readSpatialObjects(input);
		harness.expectTrue(result.kind == LineOutcome::Kind::Produced && result.filters.size() == 1,
			"each spatial gain accepts the limits even if their sum exceeds them");
	}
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
	Render direct(layout);
	DiagnosticRender diagnostic(direct.engine, 48000, frames);
	harness.require(diagnostic.filter.objectDelaySeconds() == 0, "no converter delay at 48 kHz");
	direct.feed.grant(0);
	direct.capture(2, 0, -1, frames, 73);
	const auto original = direct.process();
	harness.require(original[2 * 73] == 1 && std::count(original.begin(), original.end(), 0.0f) == 2 * frames - 1,
		"a direct impulse stays at its original frame without spreading");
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
