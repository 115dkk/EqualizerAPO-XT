/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include <atomic>

#include "hwy/highway.h"

#include "dsp/SilentChannels.h"
#include "runtime/memory/AlignedMemory.h"

namespace hn = hwy::HWY_NAMESPACE;

namespace
{
std::atomic<bool> skippingEnabled{true};
}

namespace silence
{
#pragma AVRT_CODE_BEGIN
bool isDigital(const double* samples, std::size_t count) noexcept
{
	const hn::ScalableTag<double> d;
	const std::size_t lanes = hn::Lanes(d);
	const auto zero = hn::Zero(d);
	std::size_t i = 0;
	// A channel with sound leaves at its first vectors. The OR of the bits is
	// zero, or subnormal, only when each of the four is.
	for (; i + 4 * lanes <= count; i += 4 * lanes)
	{
		const auto first = hn::Or(hn::LoadU(d, samples + i), hn::LoadU(d, samples + i + lanes));
		const auto second = hn::Or(hn::LoadU(d, samples + i + 2 * lanes), hn::LoadU(d, samples + i + 3 * lanes));
		if (!hn::AllTrue(d, hn::Eq(hn::Or(first, second), zero)))
			return false;
	}
	for (; i < count; ++i)
	{
		if (samples[i] != 0.0)
			return false;
	}
	return true;
}

bool isSkippable(const double* samples, std::size_t count) noexcept
{
	return skippingEnabled.load(std::memory_order_relaxed) && isDigital(samples, count);
}
#pragma AVRT_CODE_END

void setSkippingEnabledForTests(bool enabled) noexcept
{
	skippingEnabled.store(enabled, std::memory_order_relaxed);
}
}
