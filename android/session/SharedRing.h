/*
 * EqualizerAPO-XT Android capture transport, version 1. Little-endian only.
 * Byte offsets (not a C++ struct ABI):
 *   0 u32 magic = 0x42525145 (bytes "EQRB"), 4 u32 version = 1
 *   8 u32 capacityFrames (power of two), 12 u32 channels = 2
 *  16 u32 sampleRate = 48000, 20 u32 sampleFormat = 1 (interleaved s16)
 *  64 u64 writeFrames, 128 u64 readFrames
 * 192 u64 lastWriteMonotonicNs, 200 u64 producerDroppedFrames
 * 256 capacityFrames * channels * sizeof(int16_t) bytes of sample data.
 * All reserved bytes start at zero. The mapping must be at least 8-byte aligned.
 *
 * One producer, one consumer. Initialize before sharing; never change the header
 * or resize/unmap the backing file while either party uses it. Prefer a memfd
 * sealed against shrinking/growing. Counters count ACCEPTED frames, not dropped
 * frames, and wrap modulo 2^64. A full producer drops NEW frames, increments
 * producerDroppedFrames, and NEVER changes readFrames or overwrites unread data.
 *
 * Producer: acquire readFrames, copy samples, store timestamp, release writeFrames.
 * Consumer: acquire writeFrames, copy samples, release readFrames. Timestamp and
 * drop count are atomic u64 too; timestamp is advisory (the layout has no sequence
 * number for an atomic timestamp/writeFrames pair). The consumer bounds its age.
 * Java must use aligned, process-shared acquire/release atomic accesses, NOT plain
 * ByteBuffer getLong/putLong. Use native helpers if its buffer atomic API cannot
 * provide these guarantees. C++ uses lock-free compiler atomics on mapped storage,
 * not std::atomic objects whose lifetime would have to begin in both processes.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <time.h>

namespace eapo::session
{
static_assert(std::endian::native == std::endian::little);
static_assert(__atomic_always_lock_free(8, nullptr));

class SharedRing
{
public:
	static constexpr uint32_t magic = 0x42525145;
	static constexpr size_t dataOffset = 256;
	static constexpr uint32_t channels = 2;
	static constexpr uint32_t sampleRate = 48000;
	// Bound work and allocations even if the peer supplies an enormous mapping.
	static constexpr uint32_t maximumCapacity = 1u << 20;

	static size_t mappingBytes(uint32_t capacity) noexcept
	{
		return dataOffset + static_cast<size_t>(capacity) * channels * sizeof(int16_t);
	}

	static bool initialize(void* mapping, size_t bytes, uint32_t capacity) noexcept
	{
		if (mapping == nullptr || reinterpret_cast<uintptr_t>(mapping) % 8 != 0
			|| !validCapacity(capacity) || bytes < mappingBytes(capacity))
			return false;
		std::memset(mapping, 0, mappingBytes(capacity));
		const uint32_t header[] = {magic, 1, capacity, channels, sampleRate, 1};
		std::memcpy(mapping, header, sizeof(header));
		return true;
	}

	bool attach(void* mapping, size_t bytes) noexcept
	{
		base_ = nullptr;
		capacity_ = 0;
		if (mapping == nullptr || bytes < dataOffset
			|| reinterpret_cast<uintptr_t>(mapping) % 8 != 0)
			return false;
		uint32_t header[6];
		std::memcpy(header, mapping, sizeof(header));
		if (header[0] != magic || header[1] != 1 || !validCapacity(header[2])
			|| header[3] != channels || header[4] != sampleRate || header[5] != 1
			|| bytes < mappingBytes(header[2]))
			return false;
		base_ = static_cast<unsigned char*>(mapping);
		capacity_ = header[2]; // Never trust mutable header fields again.
		if (writeFrames() - readFrames() > capacity_)
		{
			base_ = nullptr;
			capacity_ = 0;
			return false;
		}
		return true;
	}

	uint32_t capacity() const noexcept { return capacity_; }
	uint64_t writeFrames() const noexcept { return load(64); }
	uint64_t readFrames() const noexcept { return load(128); }
	uint64_t lastWriteMonotonicNs() const noexcept { return load(192); }
	uint64_t droppedFrames() const noexcept { return load(200); }
	uint32_t fill() const noexcept
	{
		// Read first: a concurrently advancing consumer must not look like wrap.
		const uint64_t read = readFrames();
		return static_cast<uint32_t>((std::min)(writeFrames() - read, uint64_t(capacity_)));
	}

	// Consumer only, with render stopped. Starting/reopening playback must not
	// replay old capture accumulated while the device or engine was unavailable.
	bool discardPending() noexcept
	{
		const uint64_t read = readFrames();
		const uint64_t write = writeFrames();
		if (write - read > capacity_)
			return false;
		store(128, write);
		return true;
	}

	// Consumer only. Copies a bounded snapshot, so a busy producer cannot keep
	// the render callback draining forever. Invalid live counters fail closed.
	uint32_t consume(float* const* planar, uint32_t limit, uint64_t& timestamp,
		bool& invalid) noexcept
	{
		const uint64_t read = readFrames();
		uint64_t write = writeFrames();
		timestamp = lastWriteMonotonicNs();
		const uint64_t newer = writeFrames();
		// Two acquire loads can observe a concurrent producer publication.
		// cppcheck-suppress knownConditionTrueFalse
		if (newer != write)
		{
			write = newer;
			timestamp = lastWriteMonotonicNs();
		}
		const uint64_t available = write - read;
		invalid = available > capacity_;
		if (invalid)
			return 0;
		const uint32_t count = static_cast<uint32_t>((std::min)(available, uint64_t(limit)));
		const auto* samples = reinterpret_cast<const int16_t*>(base_ + dataOffset);
		for (uint32_t frame = 0; frame < count; ++frame)
		{
			const size_t offset = static_cast<size_t>((read + frame) & (capacity_ - 1)) * channels;
			for (uint32_t channel = 0; channel < channels; ++channel)
				planar[channel][frame] = samples[offset + channel] * (1.0f / 32768.0f);
		}
		store(128, read + count);
		return count;
	}

	// Producer only. Returns accepted frames. Zero timestamp reads MONOTONIC
	// after the copy; a supplied timestamp is for deterministic protocol tests.
	uint32_t produce(const int16_t* interleaved, uint32_t frames, uint64_t timestamp = 0) noexcept
	{
		const uint64_t write = writeFrames();
		const uint64_t used = write - readFrames();
		if (used > capacity_ || interleaved == nullptr)
			return 0;
		const uint32_t accepted = (std::min)(frames, capacity_ - static_cast<uint32_t>(used));
		auto* samples = reinterpret_cast<int16_t*>(base_ + dataOffset);
		for (uint32_t frame = 0; frame < accepted; ++frame)
		{
			const size_t offset = static_cast<size_t>((write + frame) & (capacity_ - 1)) * channels;
			std::memcpy(samples + offset, interleaved + frame * channels, channels * sizeof(int16_t));
		}
		if (accepted != frames)
			store(200, droppedFrames() + frames - accepted);
		if (accepted != 0)
		{
			if (timestamp == 0)
			{
				timespec now{};
				clock_gettime(CLOCK_MONOTONIC, &now);
				timestamp = static_cast<uint64_t>(now.tv_sec) * 1000000000 + now.tv_nsec;
			}
			store(192, timestamp);
			store(64, write + accepted);
		}
		return accepted;
	}

private:
	static bool validCapacity(uint32_t capacity) noexcept
	{
		return capacity != 0 && capacity <= maximumCapacity && (capacity & (capacity - 1)) == 0;
	}
	uint64_t load(size_t offset) const noexcept
	{
		return __atomic_load_n(reinterpret_cast<const uint64_t*>(base_ + offset), __ATOMIC_ACQUIRE);
	}
	void store(size_t offset, uint64_t value) noexcept
	{
		__atomic_store_n(reinterpret_cast<uint64_t*>(base_ + offset), value, __ATOMIC_RELEASE);
	}
	unsigned char* base_ = nullptr;
	uint32_t capacity_ = 0;
};
}
