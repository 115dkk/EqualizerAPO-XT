/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace eapo::spatial
{
	enum class ObjectFlag : uint32_t
	{
		Fresh = 1u,
		PositionValid = 4u,
		Ends = 8u,
		// Set only by EqualizerAPO-XT when translating metadata objects. The
		// coordinates are room positions in 0..1 (right, back, up), not a direction.
		RoomPosition = 0x40000000u
	};

	// NSP renderer ABI 1, little endian. The packet need not be aligned.
	struct ObjectRecord
	{
		uint32_t identity = 0;
		uint32_t frames = 0;
		uint32_t type = 0; // 1 for dynamic objects, otherwise an AudioObjectType mask.
		uint32_t flags = 0;
		float x = 0, y = 0, z = 0; // Right, up, back.
		float gain = 1;
	};

	// Where the renderer last placed the object in one place of a stream's list.
	// The direction is right, front, up, and zero for an object without one.
	struct ObjectBearing
	{
		uint32_t identity = 0;
		bool known = false;
		std::array<double, 3> direction{};
	};

	constexpr size_t objectRecordBytes = 32;
	constexpr uint32_t maxObjectsPerBlock = 160;
	constexpr uint32_t maxFramesPerBlock = 4096;

	inline ObjectRecord decodeObjectRecord(const uint8_t* bytes) noexcept
	{
		static_assert(sizeof(ObjectRecord) == objectRecordBytes && sizeof(float) == 4);
		ObjectRecord record;
		if constexpr (std::endian::native == std::endian::little)
			std::memcpy(&record, bytes, objectRecordBytes);
		else
		{
			uint32_t words[8]{};
			for (size_t i = 0; i < 8; ++i)
			{
				const size_t offset = i * 4;
				words[i] = bytes[offset] | (uint32_t(bytes[offset + 1]) << 8)
					| (uint32_t(bytes[offset + 2]) << 16) | (uint32_t(bytes[offset + 3]) << 24);
			}
			std::memcpy(&record, words, objectRecordBytes);
		}
		return record;
	}
}
