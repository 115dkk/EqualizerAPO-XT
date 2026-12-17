/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "runtime/ipc/SpatialBeacon.h"

#include <cmath>
#include <numbers>

#include "audio/AudioObjectBeds.h"

#ifdef _WIN32
#include <atomic>
#include <cstring>
#include <sddl.h>
#include <type_traits>
#include "spatial/ObjectFeed.h"
#endif

namespace eapo::ipc::spatial
{
	Snapshot demoSnapshot(double seconds) noexcept
	{
		Snapshot result;
		result.state = State::Receiving;
		result.streams = 1;
		result.renderedBlocks = 1;
		// The beds with a speaker of their own: front, LFE, sides, rear and four heights.
		for (uint32_t bit = 1; bit <= audio::objectbeds::lastPositionedBit; ++bit)
			result.objects[result.objectCount++] = {0, bit, 1u << bit, 0, 0, 0, 0, 1, 0.02f + 0.003f * bit};

		const auto dynamic = [&result](double x, double y, double z, float peak) {
			const uint32_t id = result.objectCount + 1;
			result.objects[result.objectCount++] = {0, id, 1, 4, static_cast<float>(x), static_cast<float>(y),
				static_cast<float>(z), 1, peak};
		};
		const double t = std::isfinite(seconds) ? seconds : 0.0;
		const double circle = t * (std::numbers::pi / 4);
		const double arc = (1 + std::sin(t * 0.6)) * (std::numbers::pi / 2);
		dynamic(std::sin(circle), 0, -std::cos(circle), 0.65f);
		dynamic(-0.2, std::sin(arc), -std::cos(arc), 0.42f);
		dynamic(0.65, 0, -0.75, 0.52f);
		dynamic(std::sin(t * 0.9), 0, 0.8, 0.35f);
		dynamic(0, 0.5 + 0.5 * std::sin(t * 0.7), -0.85, 0.29f);
		result.totalObjects = result.objectCount;
		return result;
	}

#ifdef _WIN32
	// Layout 1. A pipeline rebuild can briefly leave two instances on the same
	// endpoint. Give each a single-writer slot; never arbitrate on the audio thread.
	struct WriterSlot
	{
		uint64_t sequence; // Low bits: 00 free, 01 writing, 10 published.
		std::array<uint64_t, sizeof(Snapshot) / sizeof(uint64_t)> words;
	};

	namespace
	{
		struct Region
		{
			uint64_t signature; // Magic followed by layout, installed together.
			std::array<WriterSlot, 8> writers;
		};
		constexpr uint64_t kSignature = (uint64_t{1} << 32) | 0x53504145; // EAPS, layout 1
		constexpr wchar_t kSecurity[] = L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)(A;;GA;;;OW)(A;;0x5;;;AU)";
		static_assert(std::is_trivially_copyable_v<Snapshot> && sizeof(ObjectView) == 36);
		static_assert(sizeof(Snapshot) == 2368 && offsetof(Snapshot, objects) == 64);
		static_assert(sizeof(WriterSlot) == 2376 && sizeof(Region) == 19016);
		static_assert(std::atomic_ref<uint64_t>::is_always_lock_free);

		bool readSlot(const WriterSlot& slot, Snapshot& result) noexcept
		{
			const std::atomic_ref<const uint64_t> sequence(slot.sequence);
			for (unsigned attempt = 0; attempt < 4; ++attempt)
			{
				const uint64_t before = sequence.load(std::memory_order_acquire);
				if ((before & 3) == 0)
					return false;
				if ((before & 3) != 2)
					continue;
				auto* bytes = reinterpret_cast<unsigned char*>(&result);
				for (const auto& word : slot.words)
				{
					const uint64_t value = std::atomic_ref<const uint64_t>(word).load(std::memory_order_relaxed);
					std::memcpy(bytes, &value, sizeof(value));
					bytes += sizeof(value);
				}
				// Seeing even one word from the next write also orders its odd
				// sequence before this check, including on ARM64.
				std::atomic_thread_fence(std::memory_order_acquire);
				if (sequence.load(std::memory_order_relaxed) == before)
					return result.state <= State::Unavailable && result.objectCount <= maxObjects;
			}
			return false;
		}
	}

	Publication::Publication(const wchar_t* endpointGuid, State initial, const wchar_t* prefix) noexcept
	{
		error_ = mappingNameFor(name_, prefix, endpointGuid) ? create(name_) : ERROR_INVALID_NAME;
		if (published())
			setState(initial);
		else
		{
			view_.reset();
			mapping_.reset();
		}
	}

	DWORD Publication::create(const wchar_t* name) noexcept
	{
		winutil::UniqueLocalPtr<void> descriptor;
		if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kSecurity, SDDL_REVISION_1, descriptor.put(), nullptr))
			return GetLastError();
		SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor.get(), FALSE};
		mapping_.reset(CreateFileMappingW(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0, sizeof(Region), name));
		if (!mapping_)
			return GetLastError();
		view_.reset(MapViewOfFile(mapping_.get(), FILE_MAP_WRITE, 0, 0, sizeof(Region)));
		if (!view_)
			return GetLastError();
		auto& region = *static_cast<Region*>(view_.get());
		uint64_t signature = 0;
		if (!std::atomic_ref<uint64_t>(region.signature).compare_exchange_strong(signature, kSignature)
			&& signature != kSignature)
			return ERROR_REVISION_MISMATCH;
		for (auto& slot : region.writers)
		{
			std::atomic_ref<uint64_t> sequence(slot.sequence);
			uint64_t free = sequence.load();
			if ((free & 3) == 0 && sequence.compare_exchange_strong(free, free + 1))
			{
				slot_ = &slot;
				sequence_ = free + 2;
				return ERROR_SUCCESS;
			}
		}
		return ERROR_BUSY;
	}

	Publication::~Publication()
	{
		// Keep the generation across reuse, even when a reader still has a view.
		if (slot_)
			std::atomic_ref<uint64_t>(slot_->sequence).store(sequence_ - 2, std::memory_order_release);
	}

	void Publication::setState(State state) noexcept
	{
		LARGE_INTEGER now{};
		QueryPerformanceCounter(&now);
		current_.state = state;
		current_.updateTicks = static_cast<uint64_t>(now.QuadPart);
		write(current_);
	}

	void Publication::write(const Snapshot& snapshot) noexcept
	{
		if (!slot_)
			return;
		std::atomic_ref<uint64_t> sequence(slot_->sequence);
		sequence.store(sequence_ - 1, std::memory_order_relaxed);
		std::atomic_thread_fence(std::memory_order_release);
		// No non-atomic accesses to shared payload, even on a rejected read.
		const auto* bytes = reinterpret_cast<const unsigned char*>(&snapshot);
		for (auto& word : slot_->words)
		{
			uint64_t value;
			std::memcpy(&value, bytes, sizeof(value));
			std::atomic_ref<uint64_t>(word).store(value, std::memory_order_relaxed);
			bytes += sizeof(value);
		}
		sequence.store(sequence_, std::memory_order_release);
		sequence_ += 4;
	}

	void Publication::noteBlock(const eapo::spatial::ObjectFeed& feed, uint64_t ticks, bool audibleOutput) noexcept
	{
		using namespace eapo::spatial;
		current_.streams = current_.totalObjects = current_.objectCount = 0;
		current_.updateTicks = ticks;
		bool rendered = false;
		for (unsigned i = 0; i < feed.streamCount(); ++i)
		{
			const auto& view = feed.stream(i);
			current_.streams += view.bound;
			current_.underruns += view.underrun;
			if (!view.present)
				continue;
			const auto& block = view.block;
			rendered |= view.rendered;
			current_.systemBlocks += !block.sourceCleared;
			current_.formatMismatch += view.formatMismatch;
			current_.lostCleared += block.sourceCleared && !view.rendered;
			current_.totalObjects += block.objects;
			const float* samples = block.samples;
			for (uint32_t k = 0; k < block.objects && current_.objectCount < maxObjects; ++k)
			{
				const auto* bytes = block.properties + k * objectRecordBytes;
				const auto record = decodeObjectRecord(bytes);
				// Planes are packed, including unlike lengths in a rejected block.
				uint32_t frames;
				std::memcpy(&frames, bytes + block.frameCountOffset, sizeof(frames));
				float peak = 0;
				for (uint32_t f = 0; f < frames; ++f)
					peak = (std::max)(peak, std::abs(samples[f]));
				samples += frames;
				if (block.sourceCleared)
					clearedPeak_ = (std::max)(clearedPeak_, peak);
				auto shown = record;
				if (shown.flags & static_cast<uint32_t>(ObjectFlag::RoomPosition))
				{
					// Readers know one convention: right, up, back around the listener.
					shown.flags &= ~static_cast<uint32_t>(ObjectFlag::RoomPosition);
					shown.x = 2 * record.x - 1;
					shown.y = record.z;
					shown.z = 2 * record.y - 1;
				}
				current_.objects[current_.objectCount++] = {i, shown.identity, shown.type, shown.flags,
					shown.x, shown.y, shown.z, shown.gain, peak};
			}
		}
		current_.renderedBlocks += rendered;
		audibleMixed_ += rendered && audibleOutput;
		constexpr unsigned periods = 50;
		if (rendered)
			receiving_ = periods;
		else if (receiving_)
			--receiving_;
		if (current_.totalObjects)
			arriving_ = periods;
		else if (arriving_)
			--arriving_;
		current_.state = receiving_ ? State::Receiving : arriving_ ? State::SystemPlays : State::Idle;
		write(current_);
	}

	Reader::Reader(const wchar_t* endpointGuid, const wchar_t* prefix) noexcept
	{
		mappingNameFor(name_, prefix, endpointGuid);
	}

	bool Reader::read(Snapshot& out) const noexcept
	{
		// Do not keep an old section alive after the audio process exits.
		if (!name_[0])
			return false;
		winutil::UniqueHandle mapping(OpenFileMappingW(FILE_MAP_READ, FALSE, name_));
		if (!mapping)
			return false;
		winutil::UniqueMappedView view(MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, sizeof(Region)));
		if (!view)
			return false;
		const auto& region = *static_cast<const Region*>(view.get());
		if (std::atomic_ref<const uint64_t>(region.signature).load(std::memory_order_acquire) != kSignature)
			return false;
		bool found = false, haveOwner = false;
		Snapshot candidate;
		for (const auto& slot : region.writers)
		{
			if (!readSlot(slot, candidate))
				continue;
			// A waiting instance must not hide this endpoint's consumer.
			const bool owner = candidate.state <= State::SystemPlays;
			if (!found || (owner && !haveOwner) || (owner == haveOwner && candidate.updateTicks > out.updateTicks))
			{
				out = candidate;
				found = true;
				haveOwner = owner;
			}
		}
		return found;
	}
#endif
}
