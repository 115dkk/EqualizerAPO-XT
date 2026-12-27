/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>

// An interface with 20 outputs that plays on six gives every filter 14 channels
// of zeros (issue #696). A filter may skip a channel when its block is all exact
// zeros and its own state is exact zero as well: the result is then zero
// whatever the (finite) coefficients are. There is no level below which sound
// counts as silence, so a tail that is still fading is always computed.
//
// A filter that skips writes the zeros, also in place: a subnormal sample counts
// as zero here, and the full computation would have replaced it.
namespace silence
{
// Whether every sample is zero. Under the engine's denormals-are-zero mode a
// subnormal sample is zero here, as it is to the filters.
bool isDigital(const double* samples, std::size_t count) noexcept;

// isDigital(), for deciding to skip work. A test turns the skipping off to
// compare a run with the full computation.
bool isSkippable(const double* samples, std::size_t count) noexcept;
void setSkippingEnabledForTests(bool enabled) noexcept;
}
