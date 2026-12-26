/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"
#include <cmath>

#include "runtime/memory/AlignedMemory.h"
#include "services/logging/Logging.h"
#include "engine/LatencyMath.h"
#include "DelayFilter.h"
#include "diagnostics/performance/PerfProfile.h"

using std::vector;
using std::wstring;

DelayFilter::DelayFilter(double delay, bool isMs)
	: delay(delay), isMs(isMs)
{
}

// Upper bound on the per-channel delay ring buffer. A config Delay value is
// attacker-influenceable (the config directory is user-writable) and otherwise
// unbounded. Casting a huge or non-finite double to unsigned is undefined
// behaviour, and an unbounded length asks for a multi-gigabyte allocation that
// crashes audiodg. 32 Mi doubles per channel (256 MiB, ~700 s at 48 kHz) is far
// beyond any real delay line, so clamping here never affects legitimate use.
static const double kMaxDelaySamples = 32.0 * 1024.0 * 1024.0;

vector<wstring> DelayFilter::initialize(float sampleRate, unsigned maxFrameCount, vector<wstring> channelNames)
{
	delayLine.release();
	fractionalDelay.release();
	delaySamples = 0;

	channelCount = (unsigned)channelNames.size();

	double samples = isMs ? (static_cast<double>(sampleRate) * delay / 1000.0) : delay;
	if (!(samples >= 1.0))
		samples = 1.0;
	if (samples > kMaxDelaySamples)
	{
		LogFStatic(L"Delay length %.0f samples exceeds the %.0f sample cap; clamping", samples, kMaxDelaySamples);
		samples = kMaxDelaySamples;
	}
	const DelaySplit split = DelaySplit::of(samples);
	if (split.rounded)
		TraceFStatic(L"A delay of %.3f samples is too short to interpolate (it takes %u); rounded to %u",
			samples, DelaySplit::MinimumLookahead, split.wholeSamples);

	if (!delayLine.allocate(channelCount, split.wholeSamples, maxFrameCount)
		|| (split.lookahead != 0
			&& !fractionalDelay.allocate(channelCount, split.lookahead, split.fraction, maxFrameCount)))
	{
		delayLine.release();
		LogFStatic(L"Delay buffer allocation failed (%.3f samples); passing audio through", samples);
		return channelNames;
	}
	delaySamples = static_cast<unsigned>(std::floor(samples + 0.5));

	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void DelayFilter::process(double** output, double** input, unsigned frameCount)
{
	PerfScope _ps("DelayFilter::process");
	if (delayLine.empty())
	{
		// The interpolator covers the whole delay, or allocation failed at
		// initialize() and audio passes through undelayed.
		for (unsigned i = 0; i < channelCount; i++)
			if (output[i] != input[i])
				std::copy_n(input[i], frameCount, output[i]);
	}
	else
	{
		delayLine.process(output, input, frameCount);
	}
	fractionalDelay.process(output, frameCount);
}
#pragma AVRT_CODE_END

void DelayFilter::reportLatency(const vector<unsigned>& input, vector<unsigned>& output) const
{
	const size_t count = (std::min)(input.size(), output.size());
	for (size_t channel = 0; channel < count; ++channel)
		output[channel] = addLatency(input[channel], delaySamples);
}
