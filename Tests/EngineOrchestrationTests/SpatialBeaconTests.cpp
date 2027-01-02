/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <latch>
#include <numbers>
#include <optional>
#include <string>
#include <thread>

#include "runtime/ipc/SpatialBeacon.h"
#include "spatial/ObjectFeed.h"
#include "EngineOrchestrationTestSupport.h"
#include "SpatialCaptureFixture.h"

namespace
{
	using namespace eapo::ipc::spatial;
	using eapo::spatial::CaptureOutcome;
	using eapo::spatial::ObjectFeed;

	constexpr wchar_t endpoint[] = L"{0B672D6D-CAEF-45CF-AF4F-EA11E2A4B4F2}";

	std::wstring localPrefix()
	{
		return L"Local\\EAPO.SpatialBeacon.Tests." + std::to_wstring(GetCurrentProcessId()) + L".";
	}

	Snapshot numbered(uint32_t n)
	{
		Snapshot result;
		result.state = static_cast<State>(n % 6);
		result.streams = 1 + n % 8;
		result.objectCount = 1 + n % maxObjects;
		result.totalObjects = maxObjects + n;
		const uint64_t serial = (uint64_t(n) << 32) | n;
		result.renderedBlocks = serial + 1;
		result.systemBlocks = serial + 2;
		result.formatMismatch = serial + 3;
		result.lostCleared = serial + 4;
		result.underruns = serial + 5;
		result.updateTicks = serial;
		for (uint32_t k = 0; k < maxObjects; ++k)
		{
			const uint32_t id = n + k;
			const float v = static_cast<float>(id);
			result.objects[k] = {id % result.streams, id, 1u << (id % 13), id % 16, v, -v, v + 1, v + 2, v + 3};
		}
		return result;
	}

	bool identical(const Snapshot& a, const Snapshot& b)
	{
		return std::memcmp(&a, &b, sizeof(Snapshot)) == 0;
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconEndpointName)
{
	constexpr wchar_t guid[] = L"{0B672D6D-9959-4140-974E-5B5FBBB0DA3B}";
	constexpr wchar_t suffix[] = L"{0b672d6d-9959-4140-974e-5b5fbbb0da3b}";
	wchar_t name[kMappingNameCapacity];
	harness.require(mappingNameFor(name, kMappingPrefix, guid)
		&& std::wstring(name) == L"Global\\EqualizerAPO-XT.Spatial.{0b672d6d-9959-4140-974e-5b5fbbb0da3b}",
		"the endpoint property and user-session probe agree on the exact global name");
	const auto prefix = localPrefix();
	const auto local = prefix + suffix;
	{
		Publication publication(guid, State::Idle, prefix.c_str());
		winutil::UniqueHandle mapping(OpenFileMappingW(FILE_MAP_READ, FALSE, local.c_str()));
		harness.require(publication.published() && publication.name() == local && mapping,
			"the reader can open the logged section during the lock");
	}
	winutil::UniqueHandle gone(OpenFileMappingW(FILE_MAP_READ, FALSE, local.c_str()));
	const auto error = GetLastError();
	harness.require(!gone && error == ERROR_FILE_NOT_FOUND, "no section after the last publication closes");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconRoundTrip)
{
	wchar_t name[kMappingNameCapacity];
	harness.require(mappingNameFor(name, kMappingPrefix, endpoint), "make spatial mapping name");
	harness.require(std::wstring(name) == L"Global\\EqualizerAPO-XT.Spatial.{0b672d6d-caef-45cf-af4f-ea11e2a4b4f2}",
		"only the endpoint GUID is lower case");
	const auto prefix = localPrefix();
	Reader reader(L"{0b672d6d-caef-45cf-af4f-ea11e2a4b4f2}", prefix.c_str());
	Snapshot result;
	{
		Publication publication(endpoint, State::UnknownBuild, prefix.c_str());
		harness.require(publication.published() && reader.read(result) && result.state == State::UnknownBuild
			&& result.updateTicks, "inactive publishers report their reason without any callbacks");
		const auto full = numbered(63);
		publication.write(full);
		harness.require(reader.read(result) && identical(result, full), "all 64 objects and every counter survive");
	}
	harness.require(!reader.read(result), "a live reader does not retain a retired snapshot");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconMissingPublication)
{
	const auto prefix = localPrefix();
	Reader reader(endpoint, prefix.c_str());
	Snapshot result;
	harness.require(!reader.read(result), "no publication for this endpoint");
	Publication waiting(endpoint, State::OtherDevice, prefix.c_str());
	harness.require(reader.read(result) && result.state == State::OtherDevice, "reader discovers a later publication");
	{
		Publication owner(endpoint, State::Idle, prefix.c_str());
		owner.write(demoSnapshot(3));
		harness.require(reader.read(result) && result.state == State::Receiving, "the consumer wins during overlap");
	}
	harness.require(reader.read(result) && result.state == State::OtherDevice, "only the waiting instance remains");
	waiting.setState(State::Idle);
	harness.require(reader.read(result) && result.state == State::Idle, "watcher retry acquired the consumer role");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconVersion)
{
	const auto prefix = localPrefix();
	Publication publication(endpoint, State::Unavailable, prefix.c_str());
	Reader reader(endpoint, prefix.c_str());
	Snapshot result;
	harness.require(reader.read(result) && result.state == State::Unavailable, "current layout readable");
	wchar_t name[kMappingNameCapacity];
	harness.require(mappingNameFor(name, prefix.c_str(), endpoint), "make local mapping name");
	winutil::UniqueHandle mapping(OpenFileMappingW(FILE_MAP_WRITE, FALSE, name));
	harness.require(bool(mapping), "open test mapping as its creator");
	winutil::UniqueMappedView view(MapViewOfFile(mapping.get(), FILE_MAP_WRITE, 0, 0, sizeof(uint64_t)));
	harness.require(bool(view), "map the signature");
	// Change just the layout word of the real section, leaving the magic intact.
	auto& signature = *static_cast<uint64_t*>(view.get());
	harness.require(signature >> 32 == 2, "old Editors must reject snapshots containing rendered directions");
	signature = (signature & UINT32_MAX) | (uint64_t{1} << 32);
	harness.require(!reader.read(result), "an incompatible spatial layout is refused");
	Publication newWriter(endpoint, State::Idle, prefix.c_str());
	harness.require(!newWriter.published() && newWriter.error() == ERROR_REVISION_MISMATCH && !reader.read(result),
		"a second writer cannot mix rendered directions with layout one");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconConcurrentSnapshots)
{
	const auto prefix = localPrefix();
	Publication publication(endpoint, State::Idle, prefix.c_str());
	harness.require(publication.published(), "create concurrent publication");
	Reader reader(endpoint, prefix.c_str());
	std::atomic<bool> done{false}, halfway{false};
	std::latch ready(1), sampled(1);
	std::thread writer([&] {
		for (uint32_t n = 1; n <= 100000; ++n)
		{
			publication.write(numbered(n));
			if (n == 1)
				ready.count_down();
			if (n == 50000)
			{
				// Even on a single busy core the reader must see an intermediate update.
				halfway.store(true);
				sampled.wait();
			}
		}
		done.store(true);
	});
	ready.wait();
	Snapshot result;
	bool consistent = true;
	while (!done.load())
	{
		const bool checkpoint = halfway.exchange(false);
		const bool accepted = reader.read(result);
		if (accepted && !identical(result, numbered(static_cast<uint32_t>(result.updateTicks))))
			consistent = false;
		if (checkpoint)
		{
			consistent &= accepted && identical(result, numbered(50000));
			sampled.count_down();
		}
	}
	writer.join();
	harness.require(consistent && reader.read(result) && identical(result, numbered(100000)),
		"no accepted snapshot mixes words from different updates");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconDemo)
{
	const auto start = demoSnapshot(0);
	const auto later = demoSnapshot(1.25);
	harness.require(identical(later, demoSnapshot(1.25)), "the same time always produces the same snapshot");
	harness.require(start.state == State::Receiving && start.objectCount == 17 && start.totalObjects == 17,
		"demo contains the 7.1.4 bed and five dynamic objects");
	for (uint32_t k = 0; k < 12; ++k)
		harness.require(start.objects[k].type == (2u << k) && start.objects[k].peak > 0 && start.objects[k].peak < 0.1f,
			"a quiet bed object for each position");
	for (int step = -50; step <= 100; ++step)
	{
		const auto sample = demoSnapshot(step * 0.1);
		for (uint32_t k = 12; k < 17; ++k)
		{
			const auto& p = sample.objects[k];
			const float squared = p.x * p.x + p.y * p.y + p.z * p.z;
			harness.require(p.type == 1 && std::isfinite(squared) && squared <= 4, "finite dynamic object within radius two");
		}
	}
	harness.require(start.objects[12].x != later.objects[12].x && start.objects[13].z != later.objects[13].z
		&& start.objects[14].x == later.objects[14].x && start.objects[15].x != later.objects[15].x
		&& start.objects[16].y != later.objects[16].y, "four different motions and one stationary object");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconEngine)
{
	const auto prefix = localPrefix();
	Publication publication(endpoint, State::Idle, prefix.c_str());
	Reader reader(endpoint, prefix.c_str());
	spatial_test::Fixture source({2, 65536});
	ObjectFeed feed(source.reader);
	FilterEngine engine;
	engine.setObjectFeed(&feed);
	constexpr unsigned frames = 480;
	const auto path = writeConfig(harness, L"spatial-beacon.txt", "SpatialObjects: Layout 7.1.4\n");
	initializeEngine(engine, 48000, 2, frames, path);
	Snapshot result;
	uint64_t ticks = 0;
	const auto process = [&] {
		feed.advance();
		const auto output = processDcBlock(engine, 0, 0, frames);
		publication.noteBlock(feed, ++ticks, eapo::ipc::tail::audible(output.data(), output.size()));
		harness.require(reader.read(result) && result.updateTicks == ticks, "read this engine period");
	};
	const auto capture = [&] {
		source.input.setAudio(2, frames, 1);
		auto& audio = source.input.audio;
		audio.records[0] = {73, frames, 1, 4, -0.25f, 0.5f, -0.75f, 0.625f};
		audio.records[1] = {74, frames, 1, 4u | static_cast<uint32_t>(eapo::spatial::ObjectFlag::RoomPosition), 1.0f, 0.0f, 0.0f, 1.0f};
		std::fill(audio.pcm.begin(), audio.pcm.end(), 0.125f);
		audio.pcm[frames - 1] = -0.875f;
		audio.pcm[frames] = 0.375f;
		harness.require(source.capture() == CaptureOutcome::Captured, "capture both objects");
	};
	capture();
	process();
	harness.require(result.state == State::SystemPlays && result.systemBlocks == 1 && result.renderedBlocks == 0
		&& result.objectCount == 2, "the initial unmarked block is visible and left to Windows");
	capture();
	process();
	harness.require(result.state == State::Receiving && result.streams == 1 && result.renderedBlocks == 1
		&& result.totalObjects == 2 && result.objectCount == 2, "report actual rendering and bound streams");
	const auto& p = result.objects[0];
	harness.require(p.stream == 0 && p.identity == 73 && p.type == 1 && p.flags == 4 && p.x == -0.25f && p.y == 0.5f
		&& p.z == -0.75f && p.gain == 0.625f && p.peak == 0.875f && result.objects[1].peak == 0.375f,
		"coordinates and peaks come from captured planes, not the cleared source or output");
	const auto& room = result.objects[1];
	harness.require(room.identity == 74 && room.flags == 4 && room.x == 0.5f && room.y == 0.0f
		&& std::abs(room.z + std::sqrt(0.75)) < 1e-7,
		"the front right room corner is heard and shown at the 7.1.4 right speaker (30 degrees)");
	harness.require(engine.loadConfig(path), "queue a crossfade");
	capture();
	process();
	harness.require(result.renderedBlocks == 2 && result.systemBlocks == 1, "crossfade counts one rendered block");
	harness.require(publication.summary().renderedBlocks == 2 && publication.audibleMixed() == 2
		&& publication.clearedPeak() == 0.875f, "unlock counts mixed periods with audible output and peaks before clearing");
	source.input.audio.records[0].flags = 0;
	source.input.audio.records[0].x = 0;
	source.input.audio.records[1].x = source.input.audio.records[1].y = 0.5f;
	harness.require(source.capture() == CaptureOutcome::Captured, "capture a held position and the centre");
	process();
	harness.expect(result.objects[0].x == -0.25f, "no position update keeps the rendered bearing");
	harness.expect(room.x == 0 && room.y == 0 && room.z == 0, "a room centre has no bearing to draw");
	harness.require(engine.loadConfig(path), "queue a crossfade while the object holds its position");
	for (unsigned i = 0; i < 20; ++i)
	{
		harness.require(source.capture() == CaptureOutcome::Captured, "capture the held position");
		process();
		harness.expect(result.objects[0].x == -0.25f && result.objects[0].z == -0.75f,
			"the next configuration takes over the position an object holds");
	}
	for (unsigned i = 0; i < 49; ++i)
		process();
	harness.require(result.state == State::Receiving && !result.objectCount, "status persists but objects are current");
	process();
	harness.require(result.state == State::Idle && !result.objectCount && !result.totalObjects && result.streams == 1
		&& result.underruns == 50, "exactly 50 empty periods clear receiving, before unbinding");
	for (unsigned i = 50; i < ObjectFeed::idlePeriods; ++i)
		process();
	harness.require(!result.streams && result.underruns == ObjectFeed::idlePeriods, "idle stream released");
}

TEST_CASE(EngineOrchestrationTests, testSpatialHeldPositionReachesEveryMixer)
{
	const auto prefix = localPrefix();
	Publication publication(endpoint, State::Idle, prefix.c_str());
	Reader reader(endpoint, prefix.c_str());
	spatial_test::Fixture source({1, 65536});
	ObjectFeed feed(source.reader);
	FilterEngine engine;
	engine.setObjectFeed(&feed);
	constexpr unsigned frames = 480;
	initializeEngine(engine, 48000, 2, frames, writeConfig(harness, L"spatial-held-51.txt", "SpatialObjects: Layout 5.1\n"));
	Snapshot result;
	uint64_t ticks = 0;
	// A rear corner of the room, or a record that leaves the position out.
	const auto process = [&](std::optional<float> corner, unsigned objectFrames) {
		source.input.setAudio(1, objectFrames, 1);
		source.input.audio.records[0] = {81, objectFrames, 1,
			corner ? 4u | static_cast<uint32_t>(eapo::spatial::ObjectFlag::RoomPosition) : 0u,
			corner.value_or(0.0f), corner ? 1.0f : 0.0f, 0.0f, 1.0f};
		std::fill(source.input.audio.pcm.begin(), source.input.audio.pcm.end(), 0.125f);
		harness.require(source.capture() == CaptureOutcome::Captured, "capture the object");
		feed.advance();
		processDcBlock(engine, 0, 0, frames);
		publication.noteBlock(feed, ++ticks, true);
		harness.require(reader.read(result) && result.objectCount == 1, "read this engine period");
	};
	const auto standsAt = [&](double degrees) {
		const double radians = degrees * std::numbers::pi / 180.0;
		return std::abs(result.objects[0].x - std::sin(radians)) < 1e-6
			&& std::abs(result.objects[0].z + std::cos(radians)) < 1e-6;
	};
	process(1.0f, frames);
	harness.require(result.renderedBlocks == 0, "Windows plays the block that carries the position");
	process({}, frames);
	harness.expect(result.renderedBlocks == 1 && standsAt(110), "the first rendered block knows the position all the same");
	harness.require(engine.loadConfig(writeConfig(harness, L"spatial-held-71.txt", "SpatialObjects: Layout 7.1\n")),
		"queue a crossfade to another layout");
	for (unsigned i = 0; i < 20; ++i)
		process({}, frames);
	harness.expect(standsAt(150), "the new layout places the held corner on its own rear speaker");

	const auto rendered = result.renderedBlocks;
	process(0.0f, frames / 2);
	harness.require(result.renderedBlocks == rendered, "a block of another length is left to Windows");
	for (unsigned i = 0; i < 3; ++i)
		process({}, frames);
	harness.expect(result.renderedBlocks > rendered && standsAt(-150), "a move in a block the mixer did not render is not lost");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconUnpublishedCounters)
{
	Publication publication(L"");
	harness.require(!publication.published() && publication.error() == ERROR_INVALID_NAME, "publication failed");
	spatial_test::Fixture source;
	ObjectFeed feed(source.reader);
	for (unsigned i = 0; i < 3; ++i)
	{
		source.input.setAudio(1, 4, 1);
		if (i)
			feed.grant(0);
		harness.require(source.capture() == CaptureOutcome::Captured, "capture without a section");
		feed.advance();
		if (i == 1)
			feed.noteFormatMismatch(0);
		publication.noteBlock(feed, i, false);
	}
	const auto& counts = publication.summary();
	harness.require(counts.systemBlocks == 1 && !counts.renderedBlocks && counts.formatMismatch == 1
		&& counts.lostCleared == 2 && publication.clearedPeak() == 5 && !publication.audibleMixed(),
		"count every unrendered clear, including a skipped renderer, even without a mapping");
}

TEST_CASE(EngineOrchestrationTests, testSpatialBeaconMismatchAndCap)
{
	const auto prefix = localPrefix();
	Publication publication(endpoint, State::Idle, prefix.c_str());
	Reader reader(endpoint, prefix.c_str());
	spatial_test::Fixture source({2, 65536});
	spatial_test::Endpoint other(source.base);
	ObjectFeed feed(source.reader);
	FilterEngine engine;
	engine.setObjectFeed(&feed);
	const auto path = writeConfig(harness, L"spatial-beacon-mismatch.txt", "SpatialObjects: Layout 5.1\n");
	initializeEngine(engine, 48000, 2, 480, path);
	processDcBlock(engine, 0, 0, 480);
	harness.require(engine.loadConfig(path), "crossfade two renderers over mismatched blocks");
	feed.grant(0);
	source.input.setAudio(2, 4, 1);
	source.input.audio.records[0].frames = 1;
	other.setAudio(70, 4, 100);
	harness.require(source.capture() == CaptureOutcome::Captured && source.reader.capture(other.endpoint) == CaptureOutcome::Captured,
		"capture unlike lengths on one stream and more than 64 objects on the other");
	feed.advance();
	processDcBlock(engine, 0, 0, 480);
	publication.noteBlock(feed, 42, false);
	Snapshot result;
	harness.require(reader.read(result) && result.state == State::SystemPlays && result.streams == 2
		&& result.totalObjects == 72 && result.objectCount == maxObjects, "the cap applies across streams");
	harness.require(result.formatMismatch == 2 && result.lostCleared == 1 && result.systemBlocks == 1 && !result.renderedBlocks,
		"both configurations rejected each stream but only one source had been cleared");
	harness.require(result.objects[0].peak == 2 && result.objects[1].peak == 9 && result.objects[2].stream == 1
		&& result.objects[63].identity == 161 && result.objects[63].peak == 348, "packed lengths and stream offsets");
}
