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
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistrySettings.h"
#include "Tests/FakeRegistry.h"
#include "spatial/ObjectCapture.h"
#include "spatial/ObjectMixer.h"

#include "../TestHarness.h"

namespace
{
	using namespace eapo::spatial;
	constexpr ObjectCaptureLayout small{
		.entryRva = 96, .prologueSize = 4, .prologue = {1, 2, 3, 4},
		.entrySlotCount = 2, .entrySlotRva = {16, 32}, .vtableCount = 2, .vtableRva = {48, 64},
		.blockSearchStart = -128, .blockSearchEnd = -64, .blockSearchStep = 8, .maxBufferIndex = 1,
		.flagOffset = 12, .countOffset = 16, .indexOffset = 20, .descPtrOffset = 24,
		.descPropSizeOffset = 0, .descStrideOffset = 4, .propsBase = 8, .pcmBase = 16,
		.propStride = 16, .frameCountOffset = 4
	};
	constexpr ObjectCaptureOptions oneStream{1, 65536};

	template<class T>
	void put(uint8_t* at, T value)
	{
		std::memcpy(at, &value, sizeof(value));
	}

	void fillImage(uint8_t* image, const ObjectCaptureLayout& layout)
	{
		std::memcpy(image + layout.entryRva, layout.prologue.data(), layout.prologueSize);
		for (uint32_t i = 0; i < layout.entrySlotCount; ++i)
			put(image + layout.entrySlotRva[i], image + layout.entryRva);
	}

	struct Audio
	{
		std::vector<ObjectRecord> records;
		std::vector<float> pcm;

		void fill(uint32_t count, uint32_t frames, uint32_t seed)
		{
			records.resize(count);
			pcm.resize(size_t(count) * frames);
			for (uint32_t i = 0; i < count; ++i)
				records[i] = {seed + i, frames, i < 12 ? 1u << (i + 1) : 1u};
			for (size_t i = 0; i < pcm.size(); ++i)
				pcm[i] = static_cast<float>(seed + i + 1);
		}

		const uint8_t* properties() const
		{
			return reinterpret_cast<const uint8_t*>(records.data());
		}

		bool matches(const ObjectCapture::Block& block) const
		{
			return block.objects == records.size() && block.frames == records.front().frames
				&& std::memcmp(block.properties, properties(), records.size() * objectRecordBytes) == 0
				&& std::memcmp(block.samples, pcm.data(), pcm.size() * sizeof(float)) == 0;
		}
	};

	struct Endpoint
	{
		explicit Endpoint(uintptr_t imageBase, const ObjectCaptureLayout& layout = small, int offset = -96)
			: block(endpoint + offset)
		{
			put(block, imageBase + layout.vtableRva[0]);
			put(block + layout.flagOffset, uint8_t(1));
			put(block + layout.indexOffset, 0u);
			put(block + layout.descPtrOffset, desc.data());
			put(desc.data() + layout.descPropSizeOffset, 32u);
			setAudio(12, 480, 1, layout);
		}

		void setAudio(uint32_t objects, uint32_t frames, uint32_t seed, const ObjectCaptureLayout& layout = small)
		{
			put(block + layout.countOffset, objects);
			put(desc.data() + layout.descStrideOffset, frames * 4);
			audio.fill(objects, frames, seed);
			put(desc.data() + layout.propsBase, audio.properties());
			put(desc.data() + layout.pcmBase, audio.pcm.data());
		}

		alignas(8) std::array<uint8_t, 2048> storage{};
		uint8_t* endpoint = storage.data() + 1536;
		uint8_t* block;
		std::array<uint8_t, 96> desc{};
		Audio audio;
	};

	struct Fixture
	{
		std::array<uint8_t, 128> image{};
		uintptr_t base = reinterpret_cast<uintptr_t>(image.data());
		Endpoint input{base};
		ObjectCapture reader{small, base, oneStream};

		CaptureOutcome capture()
		{
			return reader.capture(input.endpoint);
		}
	};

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

	auto reject = [&](auto member, auto value)
	{
		auto invalid = small;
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
	reject(&ObjectCaptureLayout::blockSearchStart, small.blockSearchEnd);
	reject(&ObjectCaptureLayout::blockSearchStart, small.blockSearchEnd + 1);
	reject(&ObjectCaptureLayout::blockSearchStart, small.blockSearchEnd - 0x401);
	reject(&ObjectCaptureLayout::blockSearchStart, INT32_MIN);
	reject(&ObjectCaptureLayout::countOffset, small.indexOffset);
	reject(&ObjectCaptureLayout::propsBase, small.pcmBase);
	reject(&ObjectCaptureLayout::propStride, 0u);
	reject(&ObjectCaptureLayout::propStride, 0x81u);
	reject(&ObjectCaptureLayout::frameCountOffset, 29u);
	reject(&ObjectCaptureLayout::frameCountOffset, UINT32_MAX);
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureImage)
{
	std::array<uint8_t, 128> image{};
	fillImage(image.data(), small);
	harness.require(matchesImage(small, image.data(), image.size()), "all anchors match");
	image[small.entryRva + 3] ^= 1;
	harness.expectFalse(matchesImage(small, image.data(), image.size()), "one prologue byte differs");
	fillImage(image.data(), small);
	put(image.data() + small.entrySlotRva[1], image.data());
	harness.expectFalse(matchesImage(small, image.data(), image.size()), "the second slot differs");
	fillImage(image.data(), small);
	auto invalid = small;
	invalid.vtableRva[1] = UINT32_MAX;
	harness.expectFalse(matchesImage(invalid, image.data(), image.size()), "vtable outside image");
	invalid = small;
	invalid.entrySlotRva[0] = 127;
	harness.expectFalse(matchesImage(invalid, image.data(), image.size()), "slot crosses image end");
	harness.expectFalse(matchesImage(small, image.data(), small.entryRva + 3), "truncated prologue");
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
	fillImage(image, small);
	auto layout = small;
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

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureTimestamps)
{
	Fixture f;
	const Audio original = f.input.audio;
	harness.expectFalse(f.reader.silenceSource(), "source silencing defaults to off");
	LARGE_INTEGER start{}, end{};
	QueryPerformanceCounter(&start);
	harness.require(f.capture() == CaptureOutcome::Captured && f.capture() == CaptureOutcome::Captured, "publish two blocks");
	QueryPerformanceCounter(&end);
	uint64_t previous = static_cast<uint64_t>(start.QuadPart);
	for (uint64_t i = 0; i < 2; ++i)
	{
		ObjectCapture::Block block;
		harness.require(f.reader.peek(0, block) && block.sequence == i, "read timestamped block");
		harness.expect(block.captureTicks && block.captureTicks >= previous && block.captureTicks <= static_cast<uint64_t>(end.QuadPart),
			"timestamps follow the capture clock in publication order");
		previous = block.captureTicks;
		f.reader.pop(0);
	}
	harness.expect(f.input.audio.pcm == original.pcm && std::memcmp(f.input.audio.properties(), original.properties(),
		original.records.size() * objectRecordBytes) == 0, "default capture leaves the source intact");
	harness.expect(!f.reader.counters().silenced && !f.reader.counters().silenceFaults, "no attempt to clear");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureSilence)
{
	Fixture f;
	f.reader.setSilenceSource(true);
	harness.require(f.reader.silenceSource(), "source silencing enabled");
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
	harness.require(f.reader.peek(0, block) && block.objects == 3 && !block.frames, "read mixed lengths");
	harness.expect(std::memcmp(block.samples, packed, sizeof(packed)) == 0, "published samples retain their values");
	harness.expect(std::memcmp(audio.pcm.data(), cleared, sizeof(cleared)) == 0, "clear only copied bytes, including no bytes for an empty object");
	harness.expect(std::memcmp(original.properties(), audio.properties(), 3 * objectRecordBytes) == 0
		&& std::memcmp(original.properties(), block.properties, 3 * objectRecordBytes) == 0, "source and published properties unchanged");
	harness.expect(f.reader.counters().silenced == 1 && !f.reader.counters().silenceFaults, "count once per block");
	f.reader.setSilenceSource(false);
	f.input.setAudio(3, 4, 1);
	Audio restored;
	restored.fill(3, 4, 1);
	harness.require(f.capture() == CaptureOutcome::Captured && audio.pcm == restored.pcm,
		"turning off silencing takes effect immediately");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureSilenceRefusals)
{
	Fixture f;
	f.reader.setSilenceSource(true);
	for (uint32_t i = 0; i < 2; ++i)
	{
		f.input.setAudio(12, 480, i);
		harness.require(f.capture() == CaptureOutcome::Captured, "fill the queue with two beds");
	}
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
	put(f.input.desc.data() + small.pcmBase, f.input.audio.properties() + 4);
	harness.require(f.capture() == CaptureOutcome::Invalid, "samples cannot alias object properties");
	harness.expect(std::memcmp(properties.data(), f.input.audio.properties(), objectRecordBytes) == 0,
		"malformed sample pointer cannot clear properties");
	harness.expect(f.reader.counters().silenced == 2 && !f.reader.counters().silenceFaults, "only clear published blocks");
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureSilenceFault)
{
#ifdef __SANITIZE_ADDRESS__
	harness.skip("AddressSanitizer does not run intentional access violations");
#else
	Fixture f;
	f.reader.setSilenceSource(true);
	f.input.setAudio(2, 64, 7);
	const Audio original = f.input.audio;
	const size_t bytes = original.pcm.size() * sizeof(float);
	Page page(VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
	harness.require(bool(page), "allocate sample page");
	std::memcpy(page.get(), original.pcm.data(), bytes);
	DWORD previous = 0;
	harness.require(VirtualProtect(page.get(), bytes, PAGE_READONLY, &previous) != FALSE, "make PCM read-only");
	put(f.input.desc.data() + small.pcmBase, page.get());
	harness.require(f.capture() == CaptureOutcome::Captured, "write fault does not cancel publication");
	checkBlock(harness, f.reader, 0, 0, original);
	const auto totals = f.reader.counters();
	harness.expect(totals.captured == 1 && !totals.faults && totals.silenceFaults == 1 && !totals.silenced,
		"write fault is distinct from a failed capture");
	f.reader.pop(0);
	put(f.input.desc.data() + small.pcmBase, f.input.audio.pcm.data());
	harness.require(f.capture() == CaptureOutcome::Captured, "write fault releases the producer slot");
	checkBlock(harness, f.reader, 0, 1, original);
	harness.expect(std::all_of(f.input.audio.pcm.begin(), f.input.audio.pcm.end(), [](float value) { return value == 0; })
		&& f.reader.counters().silenced == 1 && f.reader.counters().silenceFaults == 1, "next writable block clears normally");
#endif
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureSilenceSetting)
{
	test::FakeRegistry registry;
	harness.expectFalse(readSpatialObjectSilence(registry), "missing key defaults to off");
	registry.seedString(APP_REGPATH, spatialObjectTapValueName, L"true");
	harness.expectFalse(readSpatialObjectSilence(registry), "capturing does not imply silencing");
	registry.seedDword(APP_REGPATH, spatialObjectSilenceValueName, 1);
	harness.expectFalse(readSpatialObjectSilence(registry), "only a string can enable silencing");
	registry.seedString(APP_REGPATH, spatialObjectSilenceValueName, L"True");
	harness.expectFalse(readSpatialObjectSilence(registry), "the opt-in is case sensitive");
	registry.seedString(APP_REGPATH, spatialObjectSilenceValueName, L"true");
	harness.expect(readSpatialObjectSilence(registry), "explicit opt-in enables silencing");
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
	refuse(b + small.flagOffset, uint8_t(0), CaptureOutcome::NotReady);
	refuse(b + small.countOffset, 0u);
	refuse(b + small.countOffset, 161u);
	refuse(b + small.indexOffset, 2u);
	refuse(b + small.descPtrOffset, uintptr_t(0));
	refuse(desc + small.descPropSizeOffset, 31u);
	for (uint32_t stride : {2u, 16388u, 6u, 1916u})
		refuse(desc + small.descStrideOffset, stride);
	refuse(reinterpret_cast<uint8_t*>(&f.input.audio.records[1].frames), 4097u);
	refuse(desc + small.propsBase, uintptr_t(0));
	refuse(desc + small.pcmBase, uintptr_t(0));
}

TEST_CASE(EngineOrchestrationTests, testSpatialCaptureChangingIndex)
{
	Fixture f;
	Audio otherIndex;
	otherIndex.fill(12, 480, 12000);
	put(f.input.desc.data() + small.propsBase + small.propStride, otherIndex.properties());
	put(f.input.desc.data() + small.pcmBase + small.propStride, otherIndex.pcm.data());
	std::atomic_ref<uint32_t> index(*reinterpret_cast<uint32_t*>(f.input.block + small.indexOffset));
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
	put(f.input.block, f.base + small.vtableRva[1]);
	harness.require(f.capture() == CaptureOutcome::Captured, "second vtable matches");
	put(f.input.block, uintptr_t(0));
	harness.expect(f.capture() == CaptureOutcome::VtableMismatch, "cached offset no longer matches");
	put(f.input.block, f.base + small.vtableRva[0]);
	harness.require(f.capture() == CaptureOutcome::Captured, "restored vtable matches");
	const auto totals = f.reader.counters();
	harness.expect(totals.blockNotFound == 1 && totals.vtableMismatch == 1, "distinguish lookup misses");
	harness.require(f.reader.release(0), "release old block");
	Endpoint moved(f.base, small, small.blockSearchEnd);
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
	put(f.input.block + small.descPtrOffset, reserved.get());
	ObjectCapture::Block block;
	harness.require(f.capture() == CaptureOutcome::Fault && f.reader.counters().faults == 1, "descriptor fault counted once");
	harness.expectFalse(f.reader.peek(0, block), "descriptor fault publishes nothing");
	put(f.input.block + small.descPtrOffset, f.input.desc.data());
	harness.require(f.capture() == CaptureOutcome::Captured, "fault does not strand the busy flag");
	checkBlock(harness, f.reader, 0, 0, f.input.audio);
	f.reader.pop(0);
	put(f.input.desc.data() + small.pcmBase, reserved.get());
	harness.require(f.capture() == CaptureOutcome::Fault && !f.reader.peek(0, block), "fault during copy hides partial record");
	put(f.input.desc.data() + small.pcmBase, f.input.audio.pcm.data());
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
	ObjectCapture rounded(small, f.base, {1, 65537});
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
	ObjectCapture reader(small, f.base, {2, 65536});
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
	harness.expect(rejects(small, {0, 65536}), "zero streams");
	harness.expect(rejects(small, {25, 65536}), "too many streams");
	harness.expect(rejects(small, {1, SIZE_MAX}), "unrepresentable rounded capacity");
}
