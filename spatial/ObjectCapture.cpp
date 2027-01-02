/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from Native Spatial Pipe (modules/native-capture), Copyright 2026 BestGreed and
	Native Spatial Pipe contributors, used under the Apache License, Version 2.0.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"

#ifdef _WIN32
#include "spatial/ObjectCapture.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>

#include "platform/windows/GuardedRead.h"

namespace eapo::spatial
{
	using winutil::readAt;

	namespace
	{
		// audiodg.exe 10.0.26100.9587 .. 10.0.26100.10248 (Windows 11 24H2 servicing line).
		constexpr ObjectCaptureLayout layouts[] = {
			{
				.entryRva = 0x32C40,
				.prologueSize = 16,
				.prologue = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c,
					0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57},
				.entrySlotCount = 2,
				.entrySlotRva = {0x9E5E8, 0xA1C08},
				.vtableCount = 1,
				.vtableRva = {0x9E4E8},
				.blockSearchStart = -1536,
				.blockSearchEnd = -1280,
				.blockSearchStep = 8,
				.maxBufferIndex = 1,
				.flagOffset = 1496,
				.countOffset = 1492,
				.indexOffset = 1488,
				.descPtrOffset = 1296,
				.descPropSizeOffset = 12,
				.descMetadataSizeOffset = 16,
				.descStrideOffset = 20,
				.propsBase = 40,
				.metadataBase = 48,
				.pcmBase = 56,
				.propStride = 24,
				.frameCountOffset = 4
			}
		};

		struct Header
		{
			uint32_t bytes;
			uint32_t objects;
			uint32_t frames;
			uint32_t sourceCleared;
			uint64_t sequence;
			uint64_t captureTicks;
		};
		static_assert(sizeof(Header) == 32);
		static_assert(std::atomic<uint64_t>::is_always_lock_free);

		bool inside(size_t size, uint32_t rva, size_t bytes) noexcept
		{
			return rva <= size && bytes <= size - rva;
		}
	}

	std::span<const ObjectCaptureLayout> knownObjectCaptureLayouts() noexcept
	{
		return layouts;
	}

	bool isUsable(const ObjectCaptureLayout& layout) noexcept
	{
		return layout.prologueSize && layout.prologueSize <= layout.maxPrologue
			&& layout.entrySlotCount && layout.entrySlotCount <= layout.maxEntrySlots
			&& layout.vtableCount && layout.vtableCount <= layout.maxVtables
			&& (layout.blockSearchStep == 4 || layout.blockSearchStep == 8)
			&& layout.blockSearchStart < layout.blockSearchEnd
			&& int64_t(layout.blockSearchEnd) - layout.blockSearchStart <= 0x400
			&& layout.countOffset != layout.indexOffset && layout.propsBase != layout.pcmBase
			&& (!layout.metadataBase || (layout.metadataBase != layout.propsBase && layout.metadataBase != layout.pcmBase))
			&& layout.propStride && layout.propStride <= 0x80
			&& layout.frameCountOffset <= objectRecordBytes - sizeof(uint32_t);
	}

	bool matchesImage(const ObjectCaptureLayout& layout, const uint8_t* base, size_t size) noexcept
	{
		if (!base || !isUsable(layout) || size > UINTPTR_MAX - reinterpret_cast<uintptr_t>(base)
			|| !inside(size, layout.entryRva, layout.prologueSize))
			return false;
		for (uint32_t i = 0; i < layout.entrySlotCount; ++i)
			if (!inside(size, layout.entrySlotRva[i], sizeof(uintptr_t)))
				return false;
		for (uint32_t i = 0; i < layout.vtableCount; ++i)
			if (!inside(size, layout.vtableRva[i], sizeof(uintptr_t)))
				return false;

		bool matches = false;
		return winutil::guardedRead([&]
		{
			for (uint32_t i = 0; i < layout.prologueSize; ++i)
				if (readAt<uint8_t>(&base[size_t(layout.entryRva) + i]) != layout.prologue[i])
					return;
			for (uint32_t i = 0; i < layout.entrySlotCount; ++i)
				if (readAt<const uint8_t*>(base + layout.entrySlotRva[i]) != &base[layout.entryRva])
					return;
			matches = true;
		}) && matches;
	}

	ObjectCapture::ObjectCapture(const ObjectCaptureLayout& layout, uintptr_t imageBase, const ObjectCaptureOptions& options)
		: layout_(layout), imageBase_(imageBase), count_(options.maxStreams), capacity_(options.bytesPerStream)
	{
		if (!isUsable(layout) || !count_ || count_ > 24 || capacity_ > std::bit_floor(SIZE_MAX))
			throw std::invalid_argument("Invalid spatial capture layout or queue size");
		// Step is at least four, so this sentinel cannot be a scanned offset.
		offset_.store(layout.blockSearchStart + 1, std::memory_order_relaxed);
		capacity_ = std::bit_ceil((std::max)(capacity_, size_t(64 * 1024)));
		streams_ = std::make_unique<Stream[]>(count_);
		for (unsigned i = 0; i < count_; ++i)
			streams_[i].ring = std::make_unique<uint8_t[]>(capacity_);
	}

	unsigned ObjectCapture::maxStreams() const noexcept
	{
		return count_;
	}

	bool ObjectCapture::hasVtable(const uint8_t* block) const noexcept
	{
		const auto value = readAt<uintptr_t>(block);
		for (uint32_t i = 0; i < layout_.vtableCount; ++i)
			if (value == imageBase_ + layout_.vtableRva[i])
				return true;
		return false;
	}

	ObjectCapture::Stream* ObjectCapture::findOrBind(const uint8_t* block) noexcept
	{
		for (unsigned i = 0; i < count_; ++i)
			if (streams_[i].key.load(std::memory_order_acquire) == block)
				return &streams_[i];
		for (unsigned i = 0; i < count_; ++i)
		{
			const uint8_t* empty = nullptr;
			if (streams_[i].key.compare_exchange_strong(empty, block) || empty == block)
				return &streams_[i];
		}
		return nullptr;
	}

	void ObjectCapture::grantClear(unsigned stream, unsigned blocks, uint32_t frames) noexcept
	{
		if (stream >= count_ || !blocks || frames > maxFramesPerBlock)
			return;
		auto& budget = streams_[stream].clearBudget;
		auto current = budget.load(std::memory_order_relaxed);
		const uint64_t grant = (uint64_t{frames} << 32) | blocks;
		while (current != clearDisabled && ((current >> 32) != frames || static_cast<uint32_t>(current) < blocks))
			if (budget.compare_exchange_weak(current, grant, std::memory_order_relaxed))
				break;
	}

	void ObjectCapture::revokeClear(bool untilReset) noexcept
	{
		for (unsigned i = 0; i < count_; ++i)
		{
			auto& budget = streams_[i].clearBudget;
			if (untilReset)
				budget.store(clearDisabled, std::memory_order_relaxed);
			else
				budget.fetch_and(clearDisabled, std::memory_order_relaxed);
		}
	}

	void ObjectCapture::resetConsumer() noexcept
	{
		for (unsigned i = 0; i < count_; ++i)
		{
			streams_[i].clearBudget.store(0, std::memory_order_relaxed);
			// Another endpoint may have kept the tap installed between owners.
			for (size_t remaining = queued(i); remaining; --remaining)
				pop(i);
		}
	}

	bool ObjectCapture::takeClear(Stream& stream, uint32_t frames) noexcept
	{
		auto current = stream.clearBudget.load(std::memory_order_relaxed);
		while (current && current != clearDisabled)
		{
			// A short or mixed-length packet cannot be rendered under the old
			// grant. Leave it to Windows and require a new matching observation.
			const auto required = current >> 32;
			const bool match = !required || required == frames;
			const auto next = match && static_cast<uint32_t>(current) > 1 ? current - 1 : 0;
			if (stream.clearBudget.compare_exchange_weak(current, next, std::memory_order_relaxed))
				return match;
		}
		return false;
	}

	CaptureOutcome ObjectCapture::capture(const void* endpoint) noexcept
	{
		LARGE_INTEGER entry{};
		QueryPerformanceCounter(&entry);
		// SEH can leave readBlock at any foreign load. Keep the acquired slot
		// visible across that unwind and clear it outside the guarded region.
		Stream* volatile active = nullptr;
		CaptureOutcome result = CaptureOutcome::Fault;
		if (!winutil::guardedRead([&]
		{
			result = readBlock(static_cast<const uint8_t*>(endpoint), active, static_cast<uint64_t>(entry.QuadPart));
		}))
			result = CaptureOutcome::Fault;
		if (auto* stream = active)
		{
			if (result == CaptureOutcome::Captured && stream->clearSource)
			{
				// The consumer can already have popped the record. Only the producer
				// owns this scratch, until it releases busy below.
				const bool cleared = winutil::guardedWrite([stream]
				{
					for (uint32_t i = 0; i < stream->objects; ++i)
						if (stream->lengths[i])
							std::memset(stream->pcm + i * stream->stride, 0, stream->lengths[i]);
				});
				if (!cleared)
					stream->clearBudget.store(clearDisabled, std::memory_order_relaxed);
				(cleared ? silenced_ : silenceFaults_).fetch_add(1, std::memory_order_relaxed);
			}
			stream->busy.store(false, std::memory_order_release);
		}
		totals_[static_cast<size_t>(result)].fetch_add(1, std::memory_order_relaxed);
		return result;
	}

	CaptureOutcome ObjectCapture::readBlock(const uint8_t* endpoint, Stream* volatile& active, uint64_t captureTicks) noexcept
	{
		const int32_t cached = offset_.load(std::memory_order_relaxed);
		const bool resolved = cached != layout_.blockSearchStart + 1;
		const uint8_t* block = nullptr;
		if (resolved && hasVtable(endpoint + cached))
			block = endpoint + cached;
		else
		{
			for (int64_t off = layout_.blockSearchStart; off <= layout_.blockSearchEnd; off += layout_.blockSearchStep)
			{
				if (hasVtable(endpoint + off))
				{
					block = endpoint + off;
					offset_.store(static_cast<int32_t>(off), std::memory_order_relaxed);
					break;
				}
			}
			if (!block)
				return resolved ? CaptureOutcome::VtableMismatch : CaptureOutcome::BlockNotFound;
		}

		if (readAt<uint8_t>(block + layout_.flagOffset, std::memory_order_acquire) != 1)
			return CaptureOutcome::NotReady;
		const auto count = readAt<uint32_t>(block + layout_.countOffset);
		const auto index = readAt<uint32_t>(block + layout_.indexOffset, std::memory_order_acquire);
		if (!count || count > maxObjectsPerBlock || index > layout_.maxBufferIndex)
			return CaptureOutcome::Invalid;

		Stream* stream = findOrBind(block);
		if (!stream)
			return CaptureOutcome::NoStreamSlot;
		bool idle = false;
		if (!stream->busy.compare_exchange_strong(idle, true, std::memory_order_acquire))
			return CaptureOutcome::Busy;
		active = stream;
		// release() may have won between looking up the key and taking busy.
		if (stream->key.load(std::memory_order_acquire) != block)
			return CaptureOutcome::Busy;
		return copyBlock(*stream, block, count, index, captureTicks);
	}

	CaptureOutcome ObjectCapture::copyBlock(Stream& stream, const uint8_t* block, uint32_t count, uint32_t index,
		uint64_t captureTicks) noexcept
	{
		const auto* desc = readAt<const uint8_t*>(block + layout_.descPtrOffset);
		if (!desc)
			return CaptureOutcome::Invalid;
		const auto recordSize = readAt<uint32_t>(desc + layout_.descPropSizeOffset);
		const bool hasMetadata = recordSize == metadataRecordBytes && layout_.metadataBase != 0;
		if (recordSize != objectRecordBytes && !hasMetadata)
			return CaptureOutcome::Invalid;
		const auto stride = readAt<uint32_t>(desc + layout_.descStrideOffset);
		if (stride < 4 || stride > 16384 || stride % 4)
			return CaptureOutcome::Invalid;
		const size_t buffer = size_t(index) * layout_.propStride;
		const auto* props = readAt<const uint8_t*>(desc + layout_.propsBase + buffer);
		auto* pcm = readAt<uint8_t*>(desc + layout_.pcmBase + buffer);
		if (!props || !pcm)
			return CaptureOutcome::Invalid;

		const auto propertyStart = reinterpret_cast<uintptr_t>(props);
		const auto pcmStart = reinterpret_cast<uintptr_t>(pcm);
		const size_t sourceBytes = count * recordSize;
		if (propertyStart > UINTPTR_MAX - sourceBytes || pcmStart > UINTPTR_MAX - count * stride)
			return CaptureOutcome::Invalid;

		uintptr_t metadataStart = 0;
		size_t metadataBytes = 0;
		if (hasMetadata)
		{
			const auto metadataSize = readAt<uint32_t>(desc + layout_.descMetadataSizeOffset);
			if (metadataSize < minObjectMetadataBytes || metadataSize > maxObjectMetadataBytes)
				return CaptureOutcome::Invalid;
			const auto* metadata = readAt<const uint8_t*>(desc + layout_.metadataBase + buffer);
			metadataStart = reinterpret_cast<uintptr_t>(metadata);
			metadataBytes = count * metadataSize;
			if (!metadata || metadataStart > UINTPTR_MAX - metadataBytes)
				return CaptureOutcome::Invalid;
			for (uint32_t i = 0; i < count; ++i)
			{
				const size_t offset = i * metadataSize;
				const auto total = readAt<uint16_t>(&metadata[offset]);
				if (total < minObjectMetadataBytes || total > metadataSize)
					return CaptureOutcome::Invalid;
				readAt(props + i * metadataRecordBytes, stream.metadataRecord.data(), metadataRecordBytes);
				readAt(&metadata[offset], stream.metadataBlob.data(), total);
				// Reject a length that changed between sizing and copying the blob.
				ObjectRecord translated;
				if (readAt<uint16_t>(stream.metadataBlob.data()) != total
					|| !translateMetadataObject(stream.metadataRecord.data(), {stream.metadataBlob.data(), total}, translated))
					return CaptureOutcome::Invalid;
				std::memcpy(&stream.properties[i * objectRecordBytes], &translated, objectRecordBytes);
			}
		}
		else
			readAt(props, stream.properties.data(), sourceBytes);

		// Size the record from the exact property bytes that will be published.
		const size_t propertyBytes = count * objectRecordBytes;
		size_t bytes = sizeof(Header) + propertyBytes;
		uint32_t common = 0;
		auto& lengths = stream.lengths;
		for (uint32_t i = 0; i < count; ++i)
		{
			const auto frames = readAt<uint32_t>(&stream.properties[i * objectRecordBytes + layout_.frameCountOffset]);
			if (frames > maxFramesPerBlock || frames * 4 > stride)
				return CaptureOutcome::Invalid;
			common = i && common != frames ? 0 : frames;
			lengths[i] = frames * 4;
			// A malformed descriptor must not turn properties into writable PCM.
			const auto plane = pcmStart + i * stride;
			if (lengths[i] && ((plane < propertyStart + sourceBytes && propertyStart < plane + lengths[i])
				|| (hasMetadata && plane < metadataStart + metadataBytes && metadataStart < plane + lengths[i])))
				return CaptureOutcome::Invalid;
			bytes += lengths[i];
		}
		bytes = (bytes + 7) & ~size_t(7);

		const size_t write = stream.write.load(std::memory_order_relaxed);
		const size_t used = write - stream.read.load(std::memory_order_acquire);
		const size_t start = write & (capacity_ - 1);
		const size_t tail = capacity_ - start;
		const size_t skip = bytes > tail ? tail : 0;
		if (bytes > capacity_ || (used && (used > capacity_ || skip + bytes > capacity_ - used)))
			return CaptureOutcome::Full;

		if (skip)
		{
			// The tail is always a multiple of eight. On an empty ring a large
			// record can cover the marker; oldest() recognizes this by distance.
			const uint32_t marker = 0;
			std::memcpy(stream.ring.get() + start, &marker, sizeof(marker));
		}
		const size_t record = skip ? 0 : start;
		std::memcpy(&stream.ring[record + sizeof(Header)], stream.properties.data(), propertyBytes);
		size_t sampleOffset = record + sizeof(Header) + propertyBytes;
		for (uint32_t i = 0; i < count; ++i)
		{
			readAt(pcm + i * stride, stream.ring.get() + sampleOffset, lengths[i]);
			sampleOffset += lengths[i];
		}

		std::atomic_thread_fence(std::memory_order_acquire);
		if (readAt<uint8_t>(block + layout_.flagOffset, std::memory_order_relaxed) != 1
			|| readAt<uint32_t>(block + layout_.indexOffset, std::memory_order_relaxed) != index)
			return CaptureOutcome::Invalid;
		stream.pcm = pcm;
		stream.stride = stride;
		stream.objects = count;
		// No failure path after this point: the grant belongs to this record.
		stream.clearSource = takeClear(stream, common);
		const Header header{static_cast<uint32_t>(bytes), count, common, stream.clearSource, stream.sequence, captureTicks};
		std::memcpy(&stream.ring[record], &header, sizeof(header));
		++stream.sequence;
		stream.write.store(write + skip + bytes, std::memory_order_release);
		if (hasMetadata)
			metadata_.fetch_add(1, std::memory_order_relaxed);
		return CaptureOutcome::Captured;
	}

	const uint8_t* ObjectCapture::oldest(const Stream& stream, size_t& position) const noexcept
	{
		position = stream.read.load(std::memory_order_relaxed);
		const size_t available = stream.write.load(std::memory_order_acquire) - position;
		if (!available)
			return nullptr;
		const size_t start = position & (capacity_ - 1);
		const auto* record = stream.ring.get() + start;
		if (available > capacity_ || readAt<uint32_t>(record) == 0)
		{
			position += capacity_ - start;
			return stream.ring.get();
		}
		return record;
	}

	bool ObjectCapture::peek(unsigned stream, Block& block) const noexcept
	{
		if (stream >= count_)
			return false;
		size_t position;
		const auto* record = oldest(streams_[stream], position);
		if (!record)
			return false;
		const auto header = readAt<Header>(record);
		const auto* properties = record + sizeof(Header);
		block = {header.sequence, header.captureTicks, header.objects, header.frames, properties,
			reinterpret_cast<const float*>(properties + header.objects * objectRecordBytes), header.sourceCleared != 0,
			layout_.frameCountOffset};
		return true;
	}

	void ObjectCapture::pop(unsigned stream) noexcept
	{
		if (stream >= count_)
			return;
		size_t position;
		if (const auto* record = oldest(streams_[stream], position))
			streams_[stream].read.store(position + readAt<uint32_t>(record), std::memory_order_release);
	}

	size_t ObjectCapture::queued(unsigned stream) const noexcept
	{
		if (stream >= count_)
			return 0;
		// Hold read fixed until the scan finishes. Snapshot write once so a
		// concurrent producer cannot extend the work beyond one ring.
		const Stream& state = streams_[stream];
		size_t position = state.read.load(std::memory_order_relaxed);
		const size_t end = state.write.load(std::memory_order_acquire);
		size_t blocks = 0;
		while (position != end)
		{
			const size_t offset = position & (capacity_ - 1);
			const auto bytes = readAt<uint32_t>(state.ring.get() + offset);
			if (end - position > capacity_ || !bytes)
				position += capacity_ - offset;
			else
			{
				position += bytes;
				++blocks;
			}
		}
		return blocks;
	}

	bool ObjectCapture::bound(unsigned stream) const noexcept
	{
		return stream < count_ && streams_[stream].key.load(std::memory_order_acquire) != nullptr;
	}

	bool ObjectCapture::release(unsigned stream, bool onlyIfEmpty) noexcept
	{
		if (stream >= count_)
			return false;
		Stream& state = streams_[stream];
		bool idle = false;
		if (!state.busy.compare_exchange_strong(idle, true, std::memory_order_acquire))
			return false;
		// A producer may have completed between an empty peek and taking busy.
		if (onlyIfEmpty && state.read.load(std::memory_order_relaxed) != state.write.load(std::memory_order_relaxed))
		{
			state.busy.store(false, std::memory_order_release);
			return false;
		}
		state.read.store(0, std::memory_order_relaxed);
		state.write.store(0, std::memory_order_relaxed);
		state.sequence = 0;
		state.clearBudget.store(0, std::memory_order_relaxed);
		state.key.store(nullptr, std::memory_order_release);
		state.busy.store(false, std::memory_order_release);
		return true;
	}

	bool ObjectCapture::releaseStreams() noexcept
	{
		for (unsigned i = 0; i < count_; ++i)
			if (bound(i) && !release(i))
				return false;
		return true;
	}

	ObjectCapture::Counters ObjectCapture::counters() const noexcept
	{
		const auto total = [this](CaptureOutcome outcome)
		{
			return totals_[static_cast<size_t>(outcome)].load(std::memory_order_relaxed);
		};
		return {total(CaptureOutcome::Captured), total(CaptureOutcome::NotReady), total(CaptureOutcome::Invalid),
			total(CaptureOutcome::BlockNotFound), total(CaptureOutcome::VtableMismatch), total(CaptureOutcome::NoStreamSlot),
			total(CaptureOutcome::Busy), total(CaptureOutcome::Full), total(CaptureOutcome::Fault),
			silenced_.load(std::memory_order_relaxed), silenceFaults_.load(std::memory_order_relaxed),
			metadata_.load(std::memory_order_relaxed)};
	}
}
#endif
