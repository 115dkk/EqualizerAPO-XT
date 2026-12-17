/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <cwctype>
#include <string_view>

// The speaker each static bit of Windows' AudioObjectType plays through.
// The object mixer routes by this table, the Editor's field lights speakers
// by it and the beacon's demo snapshot counts by it. There were three tables
// and the Editor's stopped at bit 12, so a bed the engine played through bits
// 13 to 17 lit no speaker on the card (audit #669 TD-145).
namespace audio::objectbeds
{
	struct Bed
	{
		// AudioObjectType's value is 1u << bit. Bit 0 is a dynamic object.
		unsigned bit = 0;
		// The engine's channel name and the spelling a written layout may use.
		std::wstring_view name;
		std::wstring_view alias;
		// A bed without a speaker of its own is shared with this bit's
		// speaker at -3 dB each. 0: none.
		unsigned sharedWith = 0;
	};

	// Bits 13 to 16 are the bottom layer, which has no speakers here and
	// folds onto the floor. Bit 17 is back centre, shared by the two rears.
	inline constexpr Bed beds[] = {
		{1, L"FL", L"L"}, {2, L"FR", L"R"}, {3, L"FC", L"C"}, {4, L"LFE", L""},
		{5, L"SL", L""}, {6, L"SR", L""}, {7, L"BL", L"RL"}, {8, L"BR", L"RR"},
		{9, L"TFL", L""}, {10, L"TFR", L""}, {11, L"TBL", L"TRL"}, {12, L"TBR", L"TRR"},
		{13, L"FL", L"L"}, {14, L"FR", L"R"}, {15, L"BL", L"RL"}, {16, L"BR", L"RR"},
		{17, L"BL", L"RL", 8},
	};

	// Bits 1 to this one have a speaker position of their own.
	inline constexpr unsigned lastPositionedBit = 12;
	inline constexpr unsigned lastBit = 17;

	constexpr const Bed* find(unsigned bit) noexcept
	{
		for (const Bed& bed : beds)
			if (bed.bit == bit)
				return &bed;
		return nullptr;
	}

	inline bool sameName(std::wstring_view a, std::wstring_view b) noexcept
	{
		if (a.empty() || a.size() != b.size())
			return false;
		for (size_t i = 0; i < a.size(); ++i)
			if (std::towupper(static_cast<wint_t>(a[i])) != std::towupper(static_cast<wint_t>(b[i])))
				return false;
		return true;
	}

	// Whether a static object of this type plays through the named speaker.
	inline bool feeds(uint32_t type, std::wstring_view speaker) noexcept
	{
		for (const Bed& bed : beds)
		{
			if ((type & (1u << bed.bit)) == 0)
				continue;
			if (sameName(speaker, bed.name) || sameName(speaker, bed.alias))
				return true;
			if (const Bed* shared = bed.sharedWith != 0 ? find(bed.sharedWith) : nullptr)
				if (sameName(speaker, shared->name) || sameName(speaker, shared->alias))
					return true;
		}
		return false;
	}
}
