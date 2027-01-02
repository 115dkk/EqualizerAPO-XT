/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cmath>
#include <cstddef>

namespace audio
{
// Output below this peak counts as quiet: -120 dBFS, below what any
// listening level makes audible, and reached by a convolution tail well
// before its last sample.
inline constexpr double kAudibleLevel = 1e-6;

template<typename SampleT>
bool audible(const SampleT* samples, std::size_t count) noexcept
{
	const SampleT level = static_cast<SampleT>(kAudibleLevel);
	for (std::size_t i = 0; i < count; i++)
	{
		if (std::abs(samples[i]) > level)
			return true;
	}
	return false;
}
}
