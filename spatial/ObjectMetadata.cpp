/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "spatial/ObjectMetadata.h"

// Decoder output, little endian. The five record words are identity, frames,
// type, fresh and an unknown word. The separate blob starts with total bytes,
// magic and item count (u16 each), then eight bytes of unknown header data.
// Each item has a u32 length including itself, a u16 length excluding that u32,
// a byte field count, tagged fixed-width values and optional padding. Only
// position and unity gain are understood; other known tags have known widths
// only. Validate every item, but use the position from the last item only.
namespace eapo::spatial
{
	namespace
	{
		uint16_t read16(const uint8_t* bytes) noexcept
		{
			return static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
		}

		uint32_t read32(const uint8_t* bytes) noexcept
		{
			return read16(bytes) | (uint32_t(read16(bytes + 2)) << 16);
		}

		size_t fieldWidth(uint8_t tag) noexcept
		{
			switch (tag)
			{
			case 0x06:
				return 2;
			case 0x07:
			case 0x08:
			case 0x0A:
			case 0x0C:
			case 0x0D:
			case 0x12:
			case 0x13:
			case 0x14:
				return 1;
			case 0x09:
				return 6;
			case 0x10:
				return 3;
			case 0x15:
				return 54;
			default:
				return 0;
			}
		}

		bool readFields(std::span<const uint8_t> fields, uint8_t count, const uint8_t*& position) noexcept
		{
			position = nullptr;
			for (unsigned i = 0; i < count; ++i)
			{
				if (fields.empty())
					return false;
				const auto tag = fields.front();
				const size_t width = fieldWidth(tag);
				if (!width || width > fields.size() - 1)
					return false;
				const auto* value = fields.data() + 1;
				if (tag == 0x09)
				{
					if (read16(value) > 0x7FFF || read16(value + 2) > 0x7FFF || read16(value + 4) > 0x7FFF)
						return false;
					position = value;
				}
				else if (tag == 0x10 && (value[0] != 0x0B || value[1] != 0xFF || value[2] != 0x7F))
					return false;
				fields = fields.subspan(1 + width);
			}
			return true;
		}
	}

	bool translateMetadataObject(const uint8_t* record, std::span<const uint8_t> metadata, ObjectRecord& out) noexcept
	{
		if (!record || metadata.size() < minObjectMetadataBytes)
			return false;
		const auto total = read16(metadata.data());
		const auto count = read16(metadata.data() + 4);
		if (total < minObjectMetadataBytes || total > maxObjectMetadataBytes || total > metadata.size()
			|| read16(metadata.data() + 2) != 0x5A02 || !count)
			return false;

		auto items = metadata.first(total).subspan(minObjectMetadataBytes);
		const uint8_t* position = nullptr;
		for (unsigned i = 0; i < count; ++i)
		{
			constexpr size_t headerBytes = 7;
			if (items.size() < headerBytes)
				return false;
			const auto bytes = read32(items.data());
			if (bytes < headerBytes || bytes > items.size() || bytes != read16(items.data() + 4) + 4u)
				return false;
			if (!readFields(items.subspan(headerBytes, bytes - headerBytes), items[6], position))
				return false;
			items = items.subspan(bytes);
		}
		if (!items.empty())
			return false;

		out = {read32(record), read32(record + 4), read32(record + 8),
			read32(record + 12) ? static_cast<uint32_t>(ObjectFlag::Fresh) : 0u};
		if (out.type == 1 && position)
		{
			out.flags |= static_cast<uint32_t>(ObjectFlag::PositionValid) | static_cast<uint32_t>(ObjectFlag::RoomPosition);
			out.x = read16(position) / 32767.0f;
			out.y = read16(position + 2) / 32767.0f;
			out.z = read16(position + 4) / 32767.0f;
		}
		return true;
	}
}
