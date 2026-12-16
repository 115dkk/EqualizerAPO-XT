/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from Native Spatial Pipe (modules/native-capture), Copyright 2026 BestGreed and
	Native Spatial Pipe contributors, used under the Apache License, Version 2.0.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <latch>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>

#include "platform/windows/PointerSlotPatch.h"
#include "spatial/ObjectCapture.h"
#include "spatial/ObjectMixer.h"
#include "spatial/ObjectFeed.h"
#include "SpatialCaptureFixture.h"

#include "../TestHarness.h"

namespace
{
	using namespace eapo::spatial;
	using namespace spatial_test;

	void fillImage(uint8_t* image, const ObjectCaptureLayout& layout)
	{
		std::memcpy(image + layout.entryRva, layout.prologue.data(), layout.prologueSize);
		for (uint32_t i = 0; i < layout.entrySlotCount; ++i)
			put(image + layout.entrySlotRva[i], image + layout.entryRva);
	}

	void checkBlock(test::Harness& harness, const ObjectCapture& reader, unsigned stream, uint64_t sequence, const Audio& expected)
	{
		ObjectCapture::Block block;
		harness.require(reader.peek(stream, block), "a published block is readable");
		harness.require(block.sequence == sequence, "the stream sequence has no gap");
		harness.require(expected.matches(block), "properties and PCM are byte-exact");
	}

	struct PageTraits
	{
		using resource_type = void*;
		static void* invalid() noexcept { return nullptr; }
		static bool isValid(const void* page) noexcept { return page != nullptr; }
		static void close(void* page) noexcept { VirtualFree(page, 0, MEM_RELEASE); }
	};
	using Page = winutil::UniqueResource<PageTraits>;

	DWORD protection(void* address)
	{
		MEMORY_BASIC_INFORMATION info{};
		test::activeHarness().require(VirtualQuery(address, &info, sizeof(info)) == sizeof(info), "query slot page");
		return info.Protect;
	}

	int original() { return 17; }
	int replacement() { return 42; }
	int other() { return 99; }
}

TEST_CASE(EngineOrchestrationTests, testSpatialFeedSnapshot)
{
	Fixture f;
	ObjectFeed feed(f.reader);
	feed.advance();
	harness.require(feed.streamCount() == 1 && !feed.stream(0).present && !feed.counters().underruns,
		"unbound slots do not underrun");
	for (unsigned i = 0; i < 8; ++i)
	{
		f.input.setAudio(1, 480, i);
		harness.require(f.capture() == CaptureOutcome::Captured, "capture a period");
		feed.advance();
		const auto& view = feed.stream(0);
		harness.require(view.present && view.block.sequence == i && f.input.audio.matches(view.block), "snapshot for this period");
		checkBlock(harness, f.reader, 0, i, f.input.audio);
	}
	feed.advance();
	const auto counts = feed.counters();
	harness.require(!feed.stream(0).present && !f.reader.queued(0) && counts.advances == 10
		&& counts.exposed == 8 && counts.underruns == 1, "one missed period consumes the previous snapshot");
	harness.require(!f.reader.counters().silenced, "exposure alone never grants clearing");
}

TEST_CASE(EngineOrchestrationTests, testSpatialFeedConsumerChange)
{
	Fixture f;
	ObjectFeed feed(f.reader);
	harness.require(f.capture() == CaptureOutcome::Captured, "first owner has a block");
	feed.advance();
	feed.grant(0);
	const auto generation = feed.stream(0).generation;
	f.reader.revokeClear(true);
	feed.grant(0); // The last admitted block finishes after detach starts.
	harness.require(f.capture() == CaptureOutcome::Captured && !f.reader.counters().silenced,
		"a retiring consumer cannot rearm clearing");
	feed.resetConsumer();
	harness.require(!feed.stream(0).present && !f.reader.queued(0), "a new consumer inherits no audio");
	harness.require(f.capture() == CaptureOutcome::Captured, "capture for the new owner");
	feed.advance();
	harness.require(feed.stream(0).present && feed.stream(0).generation != generation
		&& !feed.stream(0).block.sourceCleared && feed.stream(0).block.sequence == 2,
		"no stale pop or grant on the first advance after handoff");
	feed.grant(0);
	harness.require(f.capture() == CaptureOutcome::Captured && f.reader.counters().silenced == 1,
		"the new owner can grant again");
	feed.resetConsumer();
	harness.require(f.capture() == CaptureOutcome::Captured && f.reader.counters().silenced == 1,
		"reset cancels the remaining grant");
}

TEST_CASE(EngineOrchestrationTests, testSpatialFeedBacklogAndReuse)
{
	Fixture f;
	ObjectFeed feed(f.reader);
	f.input.setAudio(1, 480, 4);
	for (unsigned i = 0; i < 5; ++i)
		harness.require(f.capture() == CaptureOutcome::Captured, "queue five periods");
	feed.advance();
	const auto generation = feed.stream(0).generation;
	harness.require(f.reader.queued(0) == ObjectFeed::maxBacklog && feed.counters().dropped == 3
		&& feed.stream(0).present && feed.stream(0).block.sequence == 3, "keep the two newest, oldest first");
	feed.advance();
	harness.require(feed.stream(0).present && feed.stream(0).block.sequence == 4, "last survivor");
	for (unsigned i = 1; i < ObjectFeed::idlePeriods; ++i)
		feed.advance();
	harness.require(f.reader.bound(0), "short gaps retain the slot");
	feed.grant(0);
	feed.advance();
	harness.require(!f.reader.bound(0) && feed.counters().released == 1, "idle stream released");
	Endpoint other(f.base);
	harness.require(f.reader.capture(other.endpoint) == CaptureOutcome::Captured, "bind a new endpoint");
	harness.expectFalse(f.reader.release(0, true), "idle release cannot discard a late publication");
	feed.advance();
	harness.require(feed.stream(0).present && feed.stream(0).generation != generation
		&& other.audio.matches(feed.stream(0).block), "rebound slot has a new generation");
}

TEST_CASE(EngineOrchestrationTests, testSpatialFeedClearedBacklog)
{
	Fixture f;
	ObjectFeed feed(f.reader);
	feed.grant(0);
	for (unsigned i = 0; i < 5; ++i)
	{
		f.input.setAudio(1, 480, i);
		harness.require(f.capture() == CaptureOutcome::Captured, "queue two cleared and three system blocks");
	}
	for (unsigned i = 0; i < 2; ++i)
	{
		feed.advance();
		const auto& view = feed.stream(0);
		harness.require(view.present && view.block.sourceCleared && view.block.sequence == i
			&& feed.counters().lateCleared == i + 1 && !feed.counters().dropped,
			"late cleared blocks survive in order");
	}
	feed.advance();
	harness.require(feed.stream(0).present && !feed.stream(0).block.sourceCleared && feed.stream(0).block.sequence == 3
		&& feed.counters().dropped == 1 && feed.counters().lateCleared == 2, "only excess system blocks are evicted");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureLayout)
{
	const auto layouts = knownObjectCaptureLayouts();
	harness.require(layouts.size() == 1 && isUsable(layouts[0]), "one known layout");
	const auto& layout = layouts[0];
	std::vector<uint8_t> image(0xA2000);
	fillImage(image.data(), layout);
	harness.require(matchesImage(layout, image.data(), image.size()), "known profile describes a consistent image");
	const auto base = reinterpret_cast<uintptr_t>(image.data());
	Endpoint input(base, layout, -1408);
	ObjectCapture reader(layout, base, oneStream);
	harness.require(reader.capture(input.endpoint) == CaptureOutcome::Captured, "known layout captures a bed");
	checkBlock(harness, reader, 0, 0, input.audio);
	reader.pop(0);
	harness.require(layout.descMetadataSizeOffset == 16 && layout.metadataBase == 48, "measured metadata offsets");
	input.setMetadata(1, layout);
	harness.require(reader.capture(input.endpoint) == CaptureOutcome::Captured, "known layout captures decoder output");
	checkBlock(harness, reader, 0, 1, input.audio);

	auto reject = [&](auto member, auto value)
	{
		auto invalid = fixtureLayout;
		invalid.*member = value;
		harness.expectFalse(isUsable(invalid), "invalid layout field is rejected");
	};
	for (uint32_t size : {0u, 33u})
		reject(&ObjectCaptureLayout::prologueSize, size);
	for (uint32_t count : {0u, 5u})
	{
		reject(&ObjectCaptureLayout::entrySlotCount, count);
		reject(&ObjectCaptureLayout::vtableCount, count);
	}
	reject(&ObjectCaptureLayout::blockSearchStep, 3u);
	reject(&ObjectCaptureLayout::blockSearchStart, fixtureLayout.blockSearchEnd);
	reject(&ObjectCaptureLayout::blockSearchStart, fixtureLayout.blockSearchEnd + 1);
	reject(&ObjectCaptureLayout::blockSearchStart, fixtureLayout.blockSearchEnd - 0x401);
	reject(&ObjectCaptureLayout::blockSearchStart, INT32_MIN);
	reject(&ObjectCaptureLayout::countOffset, fixtureLayout.indexOffset);
	reject(&ObjectCaptureLayout::propsBase, fixtureLayout.pcmBase);
	reject(&ObjectCaptureLayout::metadataBase, fixtureLayout.propsBase);
	reject(&ObjectCaptureLayout::metadataBase, fixtureLayout.pcmBase);
	reject(&ObjectCaptureLayout::propStride, 0u);
	reject(&ObjectCaptureLayout::propStride, 0x81u);
	reject(&ObjectCaptureLayout::frameCountOffset, 29u);
	reject(&ObjectCaptureLayout::frameCountOffset, UINT32_MAX);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureImage)
{
	std::array<uint8_t, 128> image{};
	fillImage(image.data(), fixtureLayout);
	harness.require(matchesImage(fixtureLayout, image.data(), image.size()), "all anchors match");
	image[fixtureLayout.entryRva + 3] ^= 1;
	harness.expectFalse(matchesImage(fixtureLayout, image.data(), image.size()), "one prologue byte differs");
	fillImage(image.data(), fixtureLayout);
	put(image.data() + fixtureLayout.entrySlotRva[1], image.data());
	harness.expectFalse(matchesImage(fixtureLayout, image.data(), image.size()), "the second slot differs");
	fillImage(image.data(), fixtureLayout);
	auto invalid = fixtureLayout;
	invalid.vtableRva[1] = UINT32_MAX;
	harness.expectFalse(matchesImage(invalid, image.data(), image.size()), "vtable outside image");
	invalid = fixtureLayout;
	invalid.entrySlotRva[0] = 127;
	harness.expectFalse(matchesImage(invalid, image.data(), image.size()), "slot crosses image end");
	harness.expectFalse(matchesImage(fixtureLayout, image.data(), fixtureLayout.entryRva + 3), "truncated prologue");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureImageFault)
{
#ifdef __SANITIZE_ADDRESS__
	harness.skip("AddressSanitizer does not run intentional access violations");
#else
	SYSTEM_INFO system{};
	GetSystemInfo(&system);
	const size_t page = system.dwPageSize;
	Page region(VirtualAlloc(nullptr, 2 * page, MEM_RESERVE, PAGE_NOACCESS));
	harness.require(bool(region), "reserve two pages for the image");
	auto* image = static_cast<uint8_t*>(VirtualAlloc(region.get(), page, MEM_COMMIT, PAGE_READWRITE));
	harness.require(image == region.get(), "commit only first page");
	fillImage(image, fixtureLayout);
	auto layout = fixtureLayout;
	layout.entrySlotRva[1] = system.dwPageSize;
	harness.expectFalse(matchesImage(layout, image, 2 * page), "fault in last slot refuses image");
#endif
}

TEST_CASE(EngineOrchestrationTests, testSpatialCapturePointerSlot)
{
	Page page(VirtualAlloc(nullptr, sizeof(void*), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
	harness.require(bool(page), "allocate slot page");
	auto** slot = static_cast<void**>(page.get());
	void* first = std::bit_cast<void*>(&original);
	void* second = std::bit_cast<void*>(&replacement);
	void* third = std::bit_cast<void*>(&other);
	*slot = first;
	DWORD previous = 0;
	harness.require(VirtualProtect(slot, sizeof(*slot), PAGE_READONLY, &previous) != FALSE, "make slot read-only");
	auto patch = winutil::patchPointerSlot(slot, first, second);
	harness.require(patch && *slot == second && std::bit_cast<int(*)()>(*slot)() == 42, "call the replacement");
	harness.expect(protection(slot) == PAGE_READONLY, "patch restored protection");
	auto owner = std::move(patch);
	patch.reset();
	harness.expect(!patch && owner && *slot == second, "only the moved owner can restore");
	owner.reset();
	harness.expect(*slot == first && protection(slot) == PAGE_READONLY, "reset restored value and protection");
	harness.expect(!winutil::patchPointerSlot(slot, third, second) && *slot == first && protection(slot) == PAGE_READONLY,
		"unexpected value is left intact");
	patch = winutil::patchPointerSlot(slot, first, second);
	auto outsider = winutil::patchPointerSlot(slot, second, third);
	harness.require(patch && outsider, "third party replaced the patched value");
	patch.reset();
	harness.expect(*slot == third && protection(slot) == PAGE_READONLY, "reset respects a later change");
	Page reserved(VirtualAlloc(nullptr, sizeof(void*), MEM_RESERVE, PAGE_NOACCESS));
	harness.require(bool(reserved), "reserve an uncommitted slot");
	harness.expect(!winutil::patchPointerSlot(static_cast<void**>(reserved.get()), first, second),
		"a slot whose protection cannot change stays unowned");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureBed)
{
	Fixture f;
	harness.require(f.capture() == CaptureOutcome::Captured, "capture 12 by 480");
	checkBlock(harness, f.reader, 0, 0, f.input.audio);
	const Audio first = f.input.audio;
	f.input.setAudio(12, 480, 99);
	harness.require(f.capture() == CaptureOutcome::Captured, "capture second block");
	checkBlock(harness, f.reader, 0, 0, first);
	f.reader.pop(0);
	checkBlock(harness, f.reader, 0, 1, f.input.audio);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureMetadata)
{
	Fixture f;
	f.input.setMetadata(1);
	const Audio expected = f.input.audio;
	harness.require(f.capture() == CaptureOutcome::Captured, "capture metadata from the second buffer");
	checkBlock(harness, f.reader, 0, 0, expected);
	harness.expect(f.reader.counters().metadata == 1 && f.input.audio.pcm == expected.pcm,
		"count one metadata block and leave system audio intact");
	f.reader.pop(0);
	f.reader.grantClear(0, 1, 480);
	harness.require(f.capture() == CaptureOutcome::Captured, "capture a granted metadata block");
	checkBlock(harness, f.reader, 0, 1, expected);
	harness.expect(f.reader.counters().metadata == 2 && f.reader.counters().silenced == 1
		&& f.input.audio.pcm == std::vector<float>(expected.pcm.size()), "clear both planes only after publication");
	f.reader.pop(0);
	put(f.input.block + fixtureLayout.indexOffset, 0u);
	put(f.input.desc.data() + fixtureLayout.descPropSizeOffset, 32u);
	f.input.setAudio(1, 480, 8);
	harness.require(f.capture() == CaptureOutcome::Captured && f.reader.counters().metadata == 2,
		"ordinary records do not increment the metadata counter");
	checkBlock(harness, f.reader, 0, 2, f.input.audio);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureMetadataRefusals)
{
	Fixture f;
	f.input.setMetadata();
	const auto original = f.input.audio.pcm;
	f.reader.grantClear(0, 1, 480);
	auto refuse = [&](uint8_t* address, auto value, const char* reason)
	{
		decltype(value) saved;
		std::memcpy(&saved, address, sizeof(saved));
		put(address, value);
		harness.require(f.capture() == CaptureOutcome::Invalid, reason);
		put(address, saved);
		const auto counts = f.reader.counters();
		harness.expect(!counts.metadata && !counts.silenced && !counts.captured && !f.reader.queued(0)
			&& f.input.audio.pcm == original, "a bad metadata block neither publishes nor clears");
	};
	auto* desc = f.input.desc.data();
	auto* second = f.input.blobs.data() + Endpoint::metadataSize;
	refuse(second + 2, uint8_t(0), "bad magic on the second object rejects the entire block");
	refuse(second, uint16_t(13), "blob smaller than its header");
	refuse(second, uint16_t(975), "blob larger than the metadata stride");
	refuse(f.input.records.data() + 24, 481u, "translated frame counts must fit the plane stride");
	for (uint32_t size : {13u, 4097u})
		refuse(desc + fixtureLayout.descMetadataSizeOffset, size, "metadata stride out of bounds");
	refuse(desc + fixtureLayout.metadataBase, uintptr_t(0), "missing metadata pointer");
	refuse(desc + fixtureLayout.metadataBase, UINTPTR_MAX - 8, "metadata address wraps");
	// Keep both planes inside the test allocation even if overlap detection regresses.
	const size_t pcmBytes = original.size() * sizeof(float);
	std::vector<uint8_t> storage(f.input.blobs.size() + pcmBytes);
	std::memcpy(storage.data(), f.input.blobs.data(), f.input.blobs.size());
	put(desc + fixtureLayout.metadataBase, storage.data());
	refuse(desc + fixtureLayout.pcmBase, storage.data() + f.input.blobs.size() - 4, "PCM cannot overlap metadata padding");
	put(desc + fixtureLayout.metadataBase, f.input.blobs.data());
	std::memcpy(storage.data(), f.input.records.data(), f.input.records.size());
	put(desc + fixtureLayout.propsBase, storage.data());
	auto* adjacent = storage.data() + f.input.records.size();
	refuse(desc + fixtureLayout.pcmBase, adjacent - 4, "PCM cannot overlap the second source record");
	auto legacy = fixtureLayout;
	legacy.metadataBase = 0;
	ObjectCapture reader(legacy, f.base, oneStream);
	harness.expect(reader.capture(f.input.endpoint) == CaptureOutcome::Invalid, "legacy layouts cannot take metadata objects");
	std::memcpy(adjacent, original.data(), pcmBytes);
	put(desc + fixtureLayout.pcmBase, adjacent);
	harness.require(f.capture() == CaptureOutcome::Captured && f.reader.counters().silenced == 1,
		"the grant survives all malformed blocks and PCM may start just after the 20-byte records");
	checkBlock(harness, f.reader, 0, 0, f.input.audio);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureTimestamps)
{
	Fixture f;
	const Audio original = f.input.audio;
	LARGE_INTEGER start{}, end{};
	QueryPerformanceCounter(&start);
	harness.require(f.capture() == CaptureOutcome::Captured && f.capture() == CaptureOutcome::Captured, "publish two blocks");
	QueryPerformanceCounter(&end);
	uint64_t previous = static_cast<uint64_t>(start.QuadPart);
	for (uint64_t i = 0; i < 2; ++i)
	{
		ObjectCapture::Block block;
		harness.require(f.reader.peek(0, block) && block.sequence == i, "read timestamped block");
		harness.expectFalse(block.sourceCleared, "without a grant the system owns the block");
		harness.expect(block.captureTicks && block.captureTicks >= previous && block.captureTicks <= static_cast<uint64_t>(end.QuadPart),
			"timestamps follow the capture clock in publication order");
		previous = block.captureTicks;
		f.reader.pop(0);
	}
	harness.expect(f.input.audio.pcm == original.pcm && std::memcmp(f.input.audio.properties(), original.properties(),
		original.records.size() * objectRecordBytes) == 0, "default capture leaves the source intact");
	harness.expect(!f.reader.counters().silenced && !f.reader.counters().silenceFaults, "no attempt to clear");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureClearBudget)
{
	Fixture f;
	auto check = [&](bool marked)
	{
		f.input.setAudio(1, 4, 9);
		const auto original = f.input.audio;
		harness.require(f.capture() == CaptureOutcome::Captured, "publish a budget test block");
		ObjectCapture::Block block;
		harness.require(f.reader.peek(0, block) && block.sourceCleared == marked && original.matches(block),
			"the mark and the original samples travel together");
		harness.require(f.input.audio.pcm == (marked ? std::vector<float>(4) : original.pcm),
			"only a marked block clears its source");
		f.reader.pop(0);
	};
	check(false);
	f.reader.grantClear(0, 2);
	check(true);
	check(true);
	check(false);
	f.reader.grantClear(0, 2);
	check(true);
	f.reader.grantClear(0, 2);
	f.reader.grantClear(0, 1);
	check(true);
	check(true);
	check(false);
	f.reader.grantClear(0, 2);
	f.reader.revokeClear();
	check(false);
	f.reader.grantClear(0, 1);
	check(true);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureSilence)
{
	Fixture f;
	f.reader.grantClear(0, 2);
	f.input.setAudio(3, 4, 1);
	auto& audio = f.input.audio;
	audio.records[0].frames = 2;
	audio.records[1].frames = 0;
	audio.records[2].frames = 3;
	constexpr float pad = -123.5f;
	std::fill(audio.pcm.begin() + 2, audio.pcm.begin() + 8, pad);
	audio.pcm.back() = pad;
	const Audio original = audio;
	const float packed[] = {2, 3, 10, 11, 12};
	const float cleared[] = {0, 0, pad, pad, pad, pad, pad, pad, 0, 0, 0, pad};
	harness.require(f.capture() == CaptureOutcome::Captured, "publish before clearing the source");
	ObjectCapture::Block block;
	harness.require(f.reader.peek(0, block) && block.sourceCleared && block.objects == 3 && !block.frames, "read mixed lengths");
	harness.expect(std::memcmp(block.samples, packed, sizeof(packed)) == 0, "published samples retain their values");
	harness.expect(std::memcmp(audio.pcm.data(), cleared, sizeof(cleared)) == 0, "clear only copied bytes, including no bytes for an empty object");
	harness.expect(std::memcmp(original.properties(), audio.properties(), 3 * objectRecordBytes) == 0
		&& std::memcmp(original.properties(), block.properties, 3 * objectRecordBytes) == 0, "source and published properties unchanged");
	harness.expect(f.reader.counters().silenced == 1 && !f.reader.counters().silenceFaults, "count once per block");
	f.reader.revokeClear();
	f.input.setAudio(3, 4, 1);
	Audio restored;
	restored.fill(3, 4, 1);
	harness.require(f.capture() == CaptureOutcome::Captured && audio.pcm == restored.pcm,
		"turning off silencing takes effect immediately");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureSilenceRefusals)
{
	Fixture f;
	f.reader.grantClear(0, 2);
	for (uint32_t i = 0; i < 2; ++i)
	{
		f.input.setAudio(12, 480, i);
		harness.require(f.capture() == CaptureOutcome::Captured, "fill the queue with two beds");
	}
	f.reader.grantClear(0, 1);
	f.input.setAudio(12, 480, 3);
	const Audio original = f.input.audio;
	harness.require(f.capture() == CaptureOutcome::Full, "third bed does not fit");
	harness.expect(f.input.audio.pcm == original.pcm, "full queue leaves all planes untouched");
	f.reader.pop(0);
	f.input.audio.records.back().frames = 481;
	harness.require(f.capture() == CaptureOutcome::Invalid, "last plane exceeds stride");
	harness.expect(f.input.audio.pcm == original.pcm && f.input.audio.records.back().frames == 481, "invalid input stays intact");
	f.input.setAudio(1, 4, 10);
	const auto properties = f.input.audio.records;
	put(f.input.desc.data() + fixtureLayout.pcmBase, f.input.audio.properties() + 4);
	harness.require(f.capture() == CaptureOutcome::Invalid, "samples cannot alias object properties");
	harness.expect(std::memcmp(properties.data(), f.input.audio.properties(), objectRecordBytes) == 0,
		"malformed sample pointer cannot clear properties");
	harness.expect(f.reader.counters().silenced == 2 && !f.reader.counters().silenceFaults, "only clear published blocks");
	f.reader.pop(0);
	f.input.setAudio(1, 4, 10);
	ObjectCapture::Block block;
	harness.require(f.capture() == CaptureOutcome::Captured && f.reader.peek(0, block) && block.sourceCleared
		&& f.reader.counters().silenced == 3, "full and invalid attempts did not spend the grant");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureSilenceFault)
{
#ifdef __SANITIZE_ADDRESS__
	harness.skip("AddressSanitizer does not run intentional access violations");
#else
	Fixture f;
	f.reader.grantClear(0, 2);
	f.input.setAudio(2, 64, 7);
	const Audio original = f.input.audio;
	const size_t bytes = original.pcm.size() * sizeof(float);
	Page page(VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
	harness.require(bool(page), "allocate sample page");
	std::memcpy(page.get(), original.pcm.data(), bytes);
	DWORD previous = 0;
	harness.require(VirtualProtect(page.get(), bytes, PAGE_READONLY, &previous) != FALSE, "make PCM read-only");
	put(f.input.desc.data() + fixtureLayout.pcmBase, page.get());
	harness.require(f.capture() == CaptureOutcome::Captured, "write fault does not cancel publication");
	checkBlock(harness, f.reader, 0, 0, original);
	const auto totals = f.reader.counters();
	harness.expect(totals.captured == 1 && !totals.faults && totals.silenceFaults == 1 && !totals.silenced,
		"write fault is distinct from a failed capture");
	ObjectCapture::Block block;
	harness.require(f.reader.peek(0, block) && block.sourceCleared, "the mark precedes the guarded write");
	f.reader.pop(0);
	f.reader.revokeClear();
	f.reader.grantClear(0, 2);
	harness.require(f.capture() == CaptureOutcome::Captured && f.reader.peek(0, block) && !block.sourceCleared
		&& f.reader.counters().silenceFaults == 1, "no repeated write fault on the same slot");
	f.reader.pop(0);
	put(f.input.desc.data() + fixtureLayout.pcmBase, f.input.audio.pcm.data());
	harness.require(f.capture() == CaptureOutcome::Captured, "write fault releases the producer slot");
	checkBlock(harness, f.reader, 0, 2, original);
	harness.require(f.reader.peek(0, block) && !block.sourceCleared && f.input.audio.pcm == original.pcm,
		"even a writable block stays with the system until release");
	harness.require(f.reader.release(0), "release the faulted stream");
	f.reader.grantClear(0, 1);
	harness.require(f.capture() == CaptureOutcome::Captured && f.reader.peek(0, block) && block.sourceCleared,
		"a rebound slot accepts a fresh grant");
	harness.expect(std::all_of(f.input.audio.pcm.begin(), f.input.audio.pcm.end(), [](float value) { return value == 0; })
		&& f.reader.counters().silenced == 1 && f.reader.counters().silenceFaults == 1, "writable block clears normally after rebind");
#endif
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureLimits)
{
	Fixture f;
	f.input.setAudio(160, 1, 1);
	harness.require(f.capture() == CaptureOutcome::Captured, "all 160 object records fit");
	checkBlock(harness, f.reader, 0, 0, f.input.audio);
	f.reader.pop(0);
	f.input.setAudio(1, 4096, 2);
	harness.require(f.capture() == CaptureOutcome::Captured, "4096 frames fit the maximum stride");
	checkBlock(harness, f.reader, 0, 1, f.input.audio);
	f.reader.pop(0);
	f.input.audio.records[0].frames = 0;
	harness.require(f.capture() == CaptureOutcome::Captured, "an object may carry only its properties");
	ObjectCapture::Block block;
	harness.require(f.reader.peek(0, block) && block.sequence == 2 && block.objects == 1 && !block.frames,
		"zero-frame object preserves its sequence and size");
	harness.expect(std::memcmp(block.properties, f.input.audio.properties(), objectRecordBytes) == 0,
		"zero-frame properties are byte-exact");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureMixedFrames)
{
	Fixture f;
	f.input.setAudio(3, 480, 7);
	f.input.audio.records[1].frames = 240;
	auto packed = f.input.audio.pcm;
	packed.erase(packed.begin() + 720, packed.begin() + 960);
	harness.require(f.capture() == CaptureOutcome::Captured, "capture mixed frames");
	ObjectCapture::Block block;
	harness.require(f.reader.peek(0, block) && block.frames == 0 && block.objects == 3, "mixed frame count reported");
	harness.expect(std::memcmp(block.properties, f.input.audio.properties(), 3 * objectRecordBytes) == 0,
		"mixed frame counts preserved");
	harness.expect(std::memcmp(block.samples, packed.data(), packed.size() * sizeof(float)) == 0,
		"the third plane follows the short second plane without a gap");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureRefusals)
{
	Fixture f;
	ObjectCapture::Block block;
	uint64_t invalid = 0;
	auto refuse = [&](uint8_t* address, auto value, CaptureOutcome reason = CaptureOutcome::Invalid)
	{
		decltype(value) saved;
		std::memcpy(&saved, address, sizeof(saved));
		put(address, value);
		harness.require(f.capture() == reason, "reject malformed input with its own outcome");
		put(address, saved);
		if (reason == CaptureOutcome::Invalid)
			++invalid;
		const auto totals = f.reader.counters();
		harness.expect(totals.notReady == 1 && totals.invalid == invalid && !totals.captured && !totals.faults,
			"count the refusal once");
		harness.expectFalse(f.reader.peek(0, block), "refusal publishes nothing");
	};
	auto* b = f.input.block;
	auto* desc = f.input.desc.data();
	refuse(b + fixtureLayout.flagOffset, uint8_t(0), CaptureOutcome::NotReady);
	refuse(b + fixtureLayout.countOffset, 0u);
	refuse(b + fixtureLayout.countOffset, 161u);
	refuse(b + fixtureLayout.indexOffset, 2u);
	refuse(b + fixtureLayout.descPtrOffset, uintptr_t(0));
	refuse(desc + fixtureLayout.descPropSizeOffset, 31u);
	for (uint32_t stride : {2u, 16388u, 6u, 1916u})
		refuse(desc + fixtureLayout.descStrideOffset, stride);
	refuse(reinterpret_cast<uint8_t*>(&f.input.audio.records[1].frames), 4097u);
	refuse(desc + fixtureLayout.propsBase, uintptr_t(0));
	refuse(desc + fixtureLayout.pcmBase, uintptr_t(0));
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureChangingIndex)
{
	Fixture f;
	Audio otherIndex;
	otherIndex.fill(12, 480, 12000);
	put(f.input.desc.data() + fixtureLayout.propsBase + fixtureLayout.propStride, otherIndex.properties());
	put(f.input.desc.data() + fixtureLayout.pcmBase + fixtureLayout.propStride, otherIndex.pcm.data());
	std::atomic_ref<uint32_t> index(*reinterpret_cast<uint32_t*>(f.input.block + fixtureLayout.indexOffset));
	std::latch started(1);
	std::jthread writer([&](std::stop_token stop)
	{
		uint32_t value = 1;
		index.store(value, std::memory_order_release);
		started.count_down();
		while (!stop.stop_requested())
		{
			value ^= 1;
			index.store(value, std::memory_order_release);
		}
	});
	started.wait();
	for (int i = 0; i < 20'000; ++i)
	{
		const auto result = f.capture();
		harness.require(result == CaptureOutcome::Captured || result == CaptureOutcome::Invalid, "only an index change can discard");
		ObjectCapture::Block block;
		if (f.reader.peek(0, block))
		{
			harness.require(result == CaptureOutcome::Captured && (f.input.audio.matches(block) || otherIndex.matches(block)),
				"properties and PCM belong to the same buffer");
			f.reader.pop(0);
		}
		else
			harness.require(result == CaptureOutcome::Invalid, "discarded block stays private");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureLookup)
{
	Fixture f;
	put(f.input.block, uintptr_t(0));
	harness.expect(f.capture() == CaptureOutcome::BlockNotFound, "initial miss");
	put(f.input.block, f.base + fixtureLayout.vtableRva[1]);
	harness.require(f.capture() == CaptureOutcome::Captured, "second vtable matches");
	put(f.input.block, uintptr_t(0));
	harness.expect(f.capture() == CaptureOutcome::VtableMismatch, "cached offset no longer matches");
	put(f.input.block, f.base + fixtureLayout.vtableRva[0]);
	harness.require(f.capture() == CaptureOutcome::Captured, "restored vtable matches");
	const auto totals = f.reader.counters();
	harness.expect(totals.blockNotFound == 1 && totals.vtableMismatch == 1, "distinguish lookup misses");
	harness.require(f.reader.release(0), "release old block");
	Endpoint moved(f.base, fixtureLayout, fixtureLayout.blockSearchEnd);
	harness.expect(f.reader.capture(moved.endpoint) == CaptureOutcome::Captured, "rescan includes the last offset");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureFault)
{
#ifdef __SANITIZE_ADDRESS__
	harness.skip("AddressSanitizer does not run intentional access violations");
#else
	Fixture f;
	Page reserved(VirtualAlloc(nullptr, 4096, MEM_RESERVE, PAGE_NOACCESS));
	harness.require(bool(reserved), "reserve unreadable page");
	put(f.input.block + fixtureLayout.descPtrOffset, reserved.get());
	ObjectCapture::Block block;
	harness.require(f.capture() == CaptureOutcome::Fault && f.reader.counters().faults == 1, "descriptor fault counted once");
	harness.expectFalse(f.reader.peek(0, block), "descriptor fault publishes nothing");
	put(f.input.block + fixtureLayout.descPtrOffset, f.input.desc.data());
	harness.require(f.capture() == CaptureOutcome::Captured, "fault does not strand the busy flag");
	checkBlock(harness, f.reader, 0, 0, f.input.audio);
	f.reader.pop(0);
	put(f.input.desc.data() + fixtureLayout.pcmBase, reserved.get());
	harness.require(f.capture() == CaptureOutcome::Fault && !f.reader.peek(0, block), "fault during copy hides partial record");
	put(f.input.desc.data() + fixtureLayout.pcmBase, f.input.audio.pcm.data());
	harness.require(f.capture() == CaptureOutcome::Captured, "slot reusable after copy fault");
	checkBlock(harness, f.reader, 0, 1, f.input.audio);
#endif
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureQueue)
{
	Fixture f;
	std::vector<Audio> expected;
	for (uint32_t i = 0; i < 10; ++i)
	{
		f.input.setAudio(12, 480, i);
		const auto outcome = f.capture();
		if (outcome == CaptureOutcome::Full)
			break;
		harness.require(outcome == CaptureOutcome::Captured, "fill queue");
		expected.push_back(f.input.audio);
	}
	harness.require(expected.size() == 2 && f.reader.counters().full == 1, "two complete beds fit in 64 KiB");
	checkBlock(harness, f.reader, 0, 0, expected[0]);
	f.reader.pop(0);
	harness.require(f.capture() == CaptureOutcome::Captured, "one pop makes room to wrap");
	checkBlock(harness, f.reader, 0, 1, expected[1]);
	f.reader.pop(0);
	checkBlock(harness, f.reader, 0, 2, f.input.audio);
	f.reader.pop(0);

	std::mt19937 random(651);
	for (uint32_t sequence = 3; sequence < 10'003; ++sequence)
	{
		const auto count = std::uniform_int_distribution<uint32_t>(1, 12)(random);
		const auto frames = std::uniform_int_distribution<uint32_t>(1, 480)(random);
		f.input.setAudio(count, frames, sequence);
		harness.require(f.capture() == CaptureOutcome::Captured, "variable record fits");
		checkBlock(harness, f.reader, 0, sequence, f.input.audio);
		f.reader.pop(0);
	}
	f.input.setAudio(12, 1024, 77);
	for (uint32_t sequence = 10'003; sequence < 10'006; ++sequence)
	{
		harness.require(f.capture() == CaptureOutcome::Captured, "a large record fits even after a short tail");
		checkBlock(harness, f.reader, 0, sequence, f.input.audio);
		f.reader.pop(0);
	}
	f.input.setAudio(12, 2048, 9);
	harness.expect(f.capture() == CaptureOutcome::Full, "one record larger than capacity cannot be published");
	ObjectCapture rounded(fixtureLayout, f.base, {1, 65537});
	harness.require(rounded.capture(f.input.endpoint) == CaptureOutcome::Captured, "capacity rounds up to a power of two");
	checkBlock(harness, rounded, 0, 0, f.input.audio);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureConcurrentQueue)
{
	Fixture f;
	constexpr uint32_t attempts = 50'000;
	std::atomic<bool> done{false};
	std::jthread producer([&]
	{
		uint32_t sequence = 0;
		for (uint32_t i = 0; i < attempts; ++i)
		{
			f.input.setAudio(3, 33, sequence);
			if (f.capture() == CaptureOutcome::Captured)
				++sequence;
		}
		done.store(true, std::memory_order_release);
	});
	uint32_t consumed = 0;
	Audio expected;
	ObjectCapture::Block block;
	auto consume = [&](uint32_t sequence)
	{
		expected.fill(3, 33, sequence);
		harness.require(block.sequence == sequence && expected.matches(block), "published sequence and payload agree");
		f.reader.pop(0);
	};
	while (!done.load(std::memory_order_acquire))
	{
		if (f.reader.peek(0, block))
		{
			consume(consumed);
			++consumed;
		}
	}
	producer.join();
	uint32_t queued = 0;
	while (f.reader.peek(0, block))
	{
		consume(consumed + queued);
		++queued;
	}
	const auto totals = f.reader.counters();
	harness.expect(totals.captured > 0 && totals.captured == consumed + queued, "all captured blocks accounted for");
	harness.expect(totals.captured + totals.full == attempts, "only a full queue can drop a block");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureStreams)
{
	Fixture f;
	Endpoint second(f.base), third(f.base);
	second.setAudio(1, 100, 1000);
	third.setAudio(2, 80, 3000);
	ObjectCapture reader(fixtureLayout, f.base, {2, 65536});
	harness.require(reader.maxStreams() == 2 && !reader.bound(0) && !reader.bound(1), "two free stream slots");
	for (auto* endpoint : {f.input.endpoint, second.endpoint, f.input.endpoint, second.endpoint})
		harness.require(reader.capture(endpoint) == CaptureOutcome::Captured, "two streams capture independently");
	harness.require(reader.bound(0) && reader.bound(1), "two bound slots");
	checkBlock(harness, reader, 0, 0, f.input.audio);
	checkBlock(harness, reader, 1, 0, second.audio);
	reader.pop(0);
	reader.pop(1);
	checkBlock(harness, reader, 0, 1, f.input.audio);
	harness.expect(reader.capture(third.endpoint) == CaptureOutcome::NoStreamSlot && reader.counters().noStreamSlot == 1,
		"no slot for a third stream");
	harness.require(reader.release(0) && !reader.bound(0), "first slot unbound");
	ObjectCapture::Block block;
	harness.expectFalse(reader.peek(0, block), "release drops unread packets");
	harness.require(reader.capture(second.endpoint) == CaptureOutcome::Captured && !reader.bound(0), "existing key wins over hole");
	harness.require(reader.capture(third.endpoint) == CaptureOutcome::Captured && reader.bound(0), "third stream occupies first slot");
	checkBlock(harness, reader, 0, 0, third.audio);
	checkBlock(harness, reader, 1, 1, second.audio);
	reader.pop(1);
	checkBlock(harness, reader, 1, 2, second.audio);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureMixer)
{
	Fixture f;
	harness.require(f.capture() == CaptureOutcome::Captured, "capture static bed");
	ObjectCapture::Block block;
	harness.require(f.reader.peek(0, block), "read bed");
	const SpeakerLayout bed({
		{L"FL", -30}, {L"FR", 30}, {L"FC", 0}, {L"LFE"}, {L"SL", -90}, {L"SR", 90}, {L"BL", -150},
		{L"BR", 150}, {L"TFL", -45, 45}, {L"TFR", 45, 45}, {L"TBL", -135, 45}, {L"TBR", 135, 45}
	});
	auto render = [&](uint32_t count, const uint8_t* properties, const float* samples)
	{
		ObjectMixerOptions options;
		options.lowFrequencyStrength = 0;
		options.maxStreams = 1;
		options.maxFrames = 480;
		ObjectMixer mixer(bed, options);
		std::vector<double> output(bed.size() * 480);
		std::vector<double*> planes(bed.size());
		for (size_t i = 0; i < bed.size(); ++i)
			planes[i] = output.data() + i * 480;
		mixer.beginBlock(480);
		harness.require(mixer.addStream(0, count, properties, samples), "mixer accepts 7.1.4 bed");
		mixer.endBlock(planes.data());
		return output;
	};
	const auto direct = render(12, f.input.audio.properties(), f.input.audio.pcm.data());
	harness.expect(direct.front() != 0 && direct == render(block.objects, block.properties, block.samples),
		"capture and original static bed render identically");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureOptions)
{
	auto rejects = [](const ObjectCaptureLayout& layout, ObjectCaptureOptions options)
	{
		try
		{
			const ObjectCapture reader(layout, 0, options);
		}
		catch (const std::invalid_argument&)
		{
			return true;
		}
		return false;
	};
	harness.expect(rejects({}, oneStream), "invalid layout");
	harness.expect(rejects(fixtureLayout, {0, 65536}), "zero streams");
	harness.expect(rejects(fixtureLayout, {25, 65536}), "too many streams");
	harness.expect(rejects(fixtureLayout, {1, SIZE_MAX}), "unrepresentable rounded capacity");
}
