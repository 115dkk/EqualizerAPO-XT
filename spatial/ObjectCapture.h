/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from Native Spatial Pipe (modules/native-capture), Copyright 2026 BestGreed and
	Native Spatial Pipe contributors, used under the Apache License, Version 2.0.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <atomic>
#include <memory>

#include "spatial/ObjectCaptureLayout.h"
#include "spatial/ObjectMetadata.h"
#include "spatial/ObjectPacket.h"

namespace eapo::spatial
{
	struct ObjectCaptureOptions
	{
		unsigned maxStreams = 8; // 1..24
		size_t bytesPerStream = 1u << 20; // Rounded up to a power of two, at least 64 KiB.
	};

	enum class CaptureOutcome
	{
		Captured, NotReady, Invalid, BlockNotFound, VtableMismatch, NoStreamSlot, Busy, Full, Fault
	};

	class ObjectCapture
	{
	public:
		ObjectCapture(const ObjectCaptureLayout& layout, uintptr_t imageBase, const ObjectCaptureOptions& options);
		ObjectCapture(const ObjectCapture&) = delete;
		ObjectCapture& operator=(const ObjectCapture&) = delete;

		unsigned maxStreams() const noexcept;
		// Grant up to max(current, blocks) further clears for this frame count.
		// Zero leaves the grant unrestricted for raw capture tests.
		void grantClear(unsigned stream, unsigned blocks, uint32_t frames = 0) noexcept;
		// Any control thread. A retiring consumer must not renew its grants
		// from a block already admitted when the host revoked them.
		void revokeClear() noexcept {revokeClear(false);}
		void revokeClear(bool untilReset) noexcept;
		// Single consumer, between owners. Discard stale views and permissions.
		void resetConsumer() noexcept;
		// One producer per endpoint, after the accessor returns. No waits or allocations.
		CaptureOutcome capture(const void* endpoint) noexcept;

		// Single consumer. The views are valid until pop or release on this stream.
		struct Block
		{
			uint64_t sequence = 0;
			uint64_t captureTicks = 0;
			uint32_t objects = 0;
			uint32_t frames = 0; // Zero if objects have different frame counts.
			const uint8_t* properties = nullptr; // objects * 32 bytes
			const float* samples = nullptr; // Packed in object order, no stride padding.
			bool sourceCleared = false;
			uint32_t frameCountOffset = 4; // Validated length in each record, even for mixed frame counts.
		};
		bool peek(unsigned stream, Block& block) const noexcept;
		void pop(unsigned stream) noexcept;
		size_t queued(unsigned stream) const noexcept;
		bool bound(unsigned stream) const noexcept;
		// Discard pending blocks and unbind. Fails without changes if a producer is active.
		bool release(unsigned stream, bool onlyIfEmpty = false) noexcept;
		// Between installations only, with producers stopped and no consumer.
		bool releaseStreams() noexcept;

		struct Counters
		{
			uint64_t captured = 0, notReady = 0, invalid = 0, blockNotFound = 0, vtableMismatch = 0;
			uint64_t noStreamSlot = 0, busy = 0, full = 0, faults = 0;
			uint64_t silenced = 0, silenceFaults = 0;
			uint64_t metadata = 0;
		};
		Counters counters() const noexcept;

	private:
		struct Stream
		{
			std::atomic<const uint8_t*> key{nullptr};
			std::atomic<bool> busy{false};
			// A single atomic makes a fault or retirement win against a
			// concurrent grant. The disable bit is above every unsigned grant.
			std::atomic<uint64_t> clearBudget{0};
			bool clearSource = false; // Producer scratch protected by busy.
			std::unique_ptr<uint8_t[]> ring;
			std::array<uint8_t, maxObjectsPerBlock * objectRecordBytes> properties{};
			std::array<uint8_t, metadataRecordBytes> metadataRecord{};
			std::array<uint8_t, maxObjectMetadataBytes> metadataBlob{};
			std::array<uint32_t, maxObjectsPerBlock> lengths{};
			uint8_t* pcm = nullptr;
			uint32_t stride = 0;
			uint32_t objects = 0;
			uint64_t sequence = 0;
			std::atomic<size_t> write{0};
			std::atomic<size_t> read{0};
		};

		bool hasVtable(const uint8_t* block) const noexcept;
		Stream* findOrBind(const uint8_t* block) noexcept;
		CaptureOutcome readBlock(const uint8_t* endpoint, Stream* volatile& active, uint64_t captureTicks) noexcept;
		CaptureOutcome copyBlock(Stream& stream, const uint8_t* block, uint32_t count, uint32_t index,
			uint64_t captureTicks) noexcept;
		const uint8_t* oldest(const Stream& stream, size_t& position) const noexcept;

		ObjectCaptureLayout layout_;
		uintptr_t imageBase_;
		unsigned count_;
		size_t capacity_;
		std::unique_ptr<Stream[]> streams_;
		std::atomic<int32_t> offset_;
		// Bits 0..31: remaining blocks, 32..62: required length, 63: disabled.
		static constexpr uint64_t clearDisabled = uint64_t{1} << 63;
		static bool takeClear(Stream& stream, uint32_t frames) noexcept;
		std::atomic<uint64_t> silenced_{0}, silenceFaults_{0}, metadata_{0};
		std::array<std::atomic<uint64_t>, static_cast<size_t>(CaptureOutcome::Fault) + 1> totals_{};
	};
}
