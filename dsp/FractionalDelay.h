/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <vector>

#include "runtime/memory/AlignedMemory.h"

// How a delay in samples is realized. The whole part goes to a DelayLine. The
// rest needs an interpolator, which has to see `lookahead` samples past the
// point it computes; those samples are taken out of the whole part, so the sum
// is the delay that was asked for and nothing is added.
struct DelaySplit
{
	// The shortest lookahead that is worth interpolating with: the response
	// stays within 0.25 dB up to 20 kHz at 44.1 kHz. A shorter delay is rounded
	// to a whole sample.
	static constexpr unsigned MinimumLookahead = 11;
	// The full interpolator, 64 taps: within 0.001 dB up to 20 kHz at 44.1 kHz.
	static constexpr unsigned MaximumLookahead = 31;

	unsigned wholeSamples = 0;
	unsigned lookahead = 0; // 0: no interpolation
	double fraction = 0.0; // 0 < fraction < 1 when lookahead is not 0
	bool rounded = false; // the delay was too short to interpolate

	// `samples` is finite, at least 1 and fits an unsigned.
	static DelaySplit of(double samples) noexcept;
};

// Delays a set of channels by lookahead + fraction samples with a
// Kaiser-windowed sinc of 2 * (lookahead + 1) taps. allocate() is the only
// allocation; process() is real-time safe.
class FractionalDelay
{
public:
	// false on allocation failure (then empty()).
	bool allocate(unsigned channelCount, unsigned lookahead, double fraction, unsigned maxFrameCount);
	void release();
	bool empty() const;
	// Filters each of the channelCount buffers in place.
	void process(double* const* channels, unsigned frameCount);

private:
	void processBlock(double* channel, double* history, unsigned frameCount) const;

	std::vector<double> taps;
	// Per channel: the last taps - 1 input samples, then room for one block.
	std::vector<AlignedMemory::UniqueAllocation<double>> histories;
	unsigned blockCapacity = 0;
};
