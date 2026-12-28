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

#include "filters/EffectCommands.h"
#include "filters/effects/HalfBand.h"
#include "filters/effects/ParallelTone.h"

namespace effects
{
class HarmonicsProcessor
{
public:
	bool prepare(const HarmonicsCommand& command, double rate, size_t channelCount);
	void process(double** output, double** input, unsigned frames) noexcept;

private:
	struct Channel
	{
		Section source, dcBlock;
		HalfBand first{HalfBand::Stage::First}, second{HalfBand::Stage::Second};
		double shape(double value) noexcept;
		double added(double input, unsigned factor) noexcept;
		bool atRest() const noexcept;
	};
	std::vector<Channel> channels;
	double amount = 0.0, drive = 1.0;
	unsigned oversampling = 1;
};
}
