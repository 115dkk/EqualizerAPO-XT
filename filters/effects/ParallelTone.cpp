/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/effects/ParallelTone.h"

#include <algorithm>
#include <cmath>

#include "dsp/SilentChannels.h"
#include "runtime/memory/AlignedMemory.h"

namespace effects
{
bool Section::stable() const
{
	return std::isfinite(b0) && std::isfinite(b1) && std::isfinite(b2)
		&& std::isfinite(a1) && std::isfinite(a2)
		&& std::abs(a2) < 1.0 && std::abs(a1) < 1.0 + a2;
}

bool usable(const Branches& branches)
{
	return std::all_of(branches.begin(), branches.end(), [](const Branch& branch) {
		return std::isfinite(branch.gain) && branch.first.stable() && (!branch.second || branch.second->stable());
	});
}

bool ParallelTone::prepare(const Branches& design, size_t channelCount)
{
	const bool good = usable(design);
	channels.assign(channelCount, good ? design : Branches{});
	return good;
}

#pragma AVRT_CODE_BEGIN
double Section::process(double input) noexcept
{
	const double output = b0 * input + z1;
	z1 = b1 * input - a1 * output + z2;
	z2 = b2 * input - a2 * output;
	return output;
}

bool atRest(const Branches& branches) noexcept
{
	return std::all_of(branches.begin(), branches.end(), [](const Branch& branch) {
		return branch.first.atRest() && (!branch.second || branch.second->atRest());
	});
}

double addTo(double start, Branches& branches, double dry) noexcept
{
	double total = start;
	for (auto& branch : branches)
	{
		double value = branch.first.process(dry);
		if (branch.second)
			value = branch.second->process(value);
		total += branch.gain * value;
	}
	return total;
}

void ParallelTone::process(double** output, double** input, unsigned frames) noexcept
{
	for (size_t ch = 0; ch < channels.size(); ++ch)
	{
		auto& branches = channels[ch];
		if (silence::isSkippable(input[ch], frames) && atRest(branches))
		{
			std::fill_n(output[ch], frames, 0.0);
			continue;
		}
		for (unsigned i = 0; i < frames; ++i)
		{
			const double dry = input[ch][i];
			output[ch][i] = addTo(dry, branches, dry);
		}
	}
}
#pragma AVRT_CODE_END
}
