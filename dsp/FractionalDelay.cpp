/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

#include "dsp/FractionalDelay.h"
#include "dsp/KaiserWindow.h"
#include "dsp/SilentChannels.h"

namespace
{
// A delay this close to a whole sample is that whole sample. At 20 kHz and
// 44.1 kHz it is a phase error of 0.16 degrees, and it lets a delay that was
// meant to be whole but was written in milliseconds ("2.26757 ms" is 99.9998
// samples) keep its samples untouched.
constexpr double kWholeTolerance = 1e-3;

// The window's shape follows the length, so the transition band stays the same
// width and only the error in the passband grows as the interpolator shrinks.
constexpr double kFullLengthBeta = 9.0;

std::vector<double> interpolatorTaps(unsigned lookahead, double fraction)
{
	const double beta = kFullLengthBeta * lookahead / DelaySplit::MaximumLookahead;
	const double halfWidth = lookahead + 1.0;
	const double centre = lookahead + fraction;
	std::vector<double> taps(2 * (static_cast<size_t>(lookahead) + 1));
	double sum = 0.0;
	for (size_t i = 0; i < taps.size(); ++i)
	{
		// The fraction is never 0 or 1, so the distance is never 0.
		const double distance = static_cast<double>(i) - centre;
		const double position = distance / halfWidth;
		const double angle = std::numbers::pi * distance;
		taps[i] = std::sin(angle) / angle
			* besselI0(beta * std::sqrt((std::max)(0.0, 1.0 - position * position)));
		sum += taps[i];
	}
	for (double& tap : taps)
		tap /= sum;
	return taps;
}
}

DelaySplit DelaySplit::of(double samples) noexcept
{
	const double nearest = std::floor(samples + 0.5);
	DelaySplit split;
	split.wholeSamples = static_cast<unsigned>(nearest);
	if (std::abs(samples - nearest) <= kWholeTolerance)
		return split;

	const double whole = std::floor(samples);
	const unsigned lookahead = static_cast<unsigned>(
		(std::min)(whole, static_cast<double>(MaximumLookahead)));
	split.rounded = lookahead < MinimumLookahead;
	if (split.rounded)
		return split;

	split.wholeSamples = static_cast<unsigned>(whole) - lookahead;
	split.lookahead = lookahead;
	split.fraction = samples - whole;
	return split;
}

bool FractionalDelay::allocate(unsigned channelCount, unsigned lookahead, double fraction, unsigned maxFrameCount)
{
	release();

	std::vector<double> preparedTaps = interpolatorTaps(lookahead, fraction);
	const unsigned capacity = (std::max)(maxFrameCount, 1u);
	const size_t length = preparedTaps.size() - 1 + capacity;
	std::vector<AlignedMemory::UniqueAllocation<double>> prepared;
	prepared.reserve(channelCount);
	for (unsigned i = 0; i < channelCount; ++i)
	{
		auto history = AlignedMemory::allocateArray<double>(length);
		if (!history)
			return false;
		std::fill_n(history.get(), length, 0.0);
		prepared.push_back(std::move(history));
	}

	taps = std::move(preparedTaps);
	histories = std::move(prepared);
	blockCapacity = capacity;
	return true;
}

void FractionalDelay::release()
{
	taps.clear();
	histories.clear();
	blockCapacity = 0;
}

bool FractionalDelay::empty() const
{
	return histories.empty();
}

#pragma AVRT_CODE_BEGIN
void FractionalDelay::process(double* const* channels, unsigned frameCount)
{
	for (size_t i = 0; i < histories.size(); ++i)
	{
		for (unsigned offset = 0; offset < frameCount; offset += blockCapacity)
			processBlock(&channels[i][offset], histories[i].get(), (std::min)(blockCapacity, frameCount - offset));
	}
}

void FractionalDelay::processBlock(double* channel, double* history, unsigned frameCount) const
{
	const size_t kept = taps.size() - 1;
	if (silence::isSkippable(channel, frameCount) && silence::isDigital(history, kept))
	{
		std::fill_n(channel, frameCount, 0.0);
		return;
	}

	const std::span samples(history, kept + frameCount);
	std::copy_n(channel, frameCount, samples.begin() + kept);
	std::fill_n(channel, frameCount, 0.0);

	// Two taps at a time over the whole block: each pass is a plain loop the
	// compiler vectorizes. The tap count is always even.
	for (size_t tap = 0; tap < taps.size(); tap += 2)
	{
		const double first = taps[tap];
		const double second = taps[tap + 1];
		const auto newer = samples.subspan(kept - tap, frameCount);
		const auto older = samples.subspan(kept - tap - 1, frameCount);
		for (unsigned frame = 0; frame < frameCount; ++frame)
			channel[frame] += first * newer[frame] + second * older[frame];
	}

	std::copy_n(samples.begin() + frameCount, kept, samples.begin());
}
#pragma AVRT_CODE_END
