/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <cstddef>
#include <vector>

#include "filters/effects/EffectDesign.h"

namespace effects
{
// Turns the low end that BassShape adds down while it is loud, so that a heavy
// bass note does not stick out. What was in the sound before stays as it is,
// the bass under the boost included. All channels follow the loudest of them.
class BassCompressor
{
public:
	// amount runs from 0 to 1: at 1 the added low end hardly rises above the
	// threshold any more. Answers false, and passes the signal through, when a
	// coefficient is unstable or not finite.
	bool prepare(const BassDesign& design, double amount, double rate, size_t channelCount);
	void process(double** output, double** input, unsigned frames) noexcept;

private:
	static constexpr unsigned Chunk = 64;

	double gainAt(double loudness) const noexcept;

	std::vector<BassDesign> channels;
	// The added low end of one chunk, channel after channel.
	std::vector<double> added;
	double amount = 0.0;
	double thresholdDb = 0.0;
	double attack = 1.0;
	double release = 1.0;
	double envelope = 0.0;
};
}
