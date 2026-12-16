/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Some applications take the driver's preferred buffer size without
	offering a choice. The Editor sets the hint for all of a user's entries;
	an application that chooses its own size still gets to do so.
*/

#pragma once

#include <algorithm>
#include <cstdint>

#include "services/registry/IRegistry.h"
#include "services/registry/RegistryPaths.h"

namespace eapo::asio::PreferredBuffer
{
	inline constexpr unsigned sizes[] = {16, 32, 64, 128, 256, 512, 1024, 2048, 4096};
	inline constexpr wchar_t key[] = USER_REGPATH L"\\ASIO";
	inline constexpr wchar_t value[] = L"BufferFrames";

	inline constexpr unsigned validated(unsigned frames) noexcept
	{
		for (const unsigned size : sizes)
		{
			if (frames == size)
				return frames;
		}
		return 0;
	}

	// Missing, unreadable or malformed: keep the device's preference.
	inline unsigned read(const IRegistry& registry) noexcept
	{
		try
		{
			return validated(static_cast<unsigned>(registry.readDWORDValue(key, value)));
		}
		catch (...)
		{
			return 0;
		}
	}

	inline void write(IRegistry& registry, unsigned frames)
	{
		registry.createKey(key);
		registry.writeDWORDValue(key, value, validated(frames));
	}

	inline constexpr long preferredFor(unsigned chosen, long minimum, long maximum, long devicePreferred, long granularity) noexcept
	{
		if (chosen == 0 || minimum <= 0 || maximum <= minimum || granularity == 0 || granularity < -1)
			return devicePreferred;
		const long frames = static_cast<long>((std::clamp<int64_t>)(chosen, minimum, maximum));
		if (granularity == -1)
			return frames; // Every choice in sizes is already a power of two.

		// Steps start at the minimum. Keep the lower one on a tie, or if
		// the next step would exceed a maximum that is not itself a step.
		const long remainder = (frames - minimum) % granularity;
		const long lower = frames - remainder;
		return remainder > granularity / 2 && granularity <= maximum - lower ? lower + granularity : lower;
	}
}
