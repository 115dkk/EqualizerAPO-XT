/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <algorithm>
#include <cstdint>

namespace eapo::power
{
	struct FloorWindow
	{
		uint64_t blocks = 0;
		unsigned worstPermille = 0;
	};

	class ProcessorFloorGovernor
	{
	public:
		explicit ProcessorFloorGovernor(unsigned base) noexcept { rebase(base); }

		unsigned observe(const FloorWindow& window) noexcept
		{
			if (window.blocks == 0)
			{
				rebase(base);
				return value;
			}
			if (window.worstPermille > raiseAbovePermille)
			{
				if (trialRemaining != 0)
				{
					calmNeeded = (std::min)(calmNeeded * 2, longestCalmWindows);
					trialRemaining = 0;
				}
				calm = 0;
				if (window.worstPermille > jumpAbovePermille)
					value = 100;
				else
					for (unsigned level : levels)
						if (level > value)
						{
							value = level;
							break;
						}
				return value;
			}
			if (trialRemaining != 0 && --trialRemaining == 0)
				calmNeeded = calmWindowsToLower;
			if (window.worstPermille >= lowerBelowPermille)
				calm = 0;
			else if (++calm >= calmNeeded)
			{
				calm = 0;
				if (value > base)
				{
					unsigned lower = base;
					for (unsigned level : levels)
						if (level > base && level < value)
							lower = level;
					value = lower;
					trialRemaining = calmWindowsToLower;
				}
			}
			return value;
		}

		unsigned current() const noexcept { return value; }
		void rebase(unsigned newBase) noexcept
		{
			base = (std::min)(newBase, 100u);
			value = base;
			calm = 0;
			calmNeeded = calmWindowsToLower;
			trialRemaining = 0;
		}

		static constexpr unsigned levels[] = {40, 60, 80, 100};
		static constexpr unsigned raiseAbovePermille = 500;
		static constexpr unsigned jumpAbovePermille = 800;
		static constexpr unsigned lowerBelowPermille = 400;
		static constexpr unsigned calmWindowsToLower = 15;
		static constexpr unsigned longestCalmWindows = 240;

	private:
		unsigned base = 0;
		unsigned value = 0;
		unsigned calm = 0;
		unsigned calmNeeded = calmWindowsToLower;
		unsigned trialRemaining = 0;
	};
}
