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

bool ParallelTone::prepare(const Branches& design, size_t channelCount)
{
	for (const auto& branch : design)
	{
		if (!std::isfinite(branch.gain) || !branch.first.stable() || (branch.second && !branch.second->stable()))
		{
			channels.assign(channelCount, Branches{});
			return false;
		}
	}
	channels.assign(channelCount, design);
	return true;
}

#pragma AVRT_CODE_BEGIN
double Section::process(double input) noexcept
{
	const double output = b0 * input + z1;
	z1 = b1 * input - a1 * output + z2;
	z2 = b2 * input - a2 * output;
	return output;
}

void ParallelTone::process(double** output, double** input, unsigned frames) noexcept
{
	for (size_t ch = 0; ch < channels.size(); ++ch)
	{
		auto& branches = channels[ch];
		if (silence::isSkippable(input[ch], frames)
			&& std::all_of(branches.begin(), branches.end(), [](const Branch& branch) {
				return branch.first.atRest() && (!branch.second || branch.second->atRest());
			}))
		{
			if (output[ch] != input[ch])
				std::fill_n(output[ch], frames, 0.0);
			continue;
		}
		for (unsigned i = 0; i < frames; ++i)
		{
			const double dry = input[ch][i];
			double sum = dry;
			for (auto& branch : branches)
			{
				double value = branch.first.process(dry);
				if (branch.second)
					value = branch.second->process(value);
				sum += branch.gain * value;
			}
			output[ch][i] = sum;
		}
	}
}
#pragma AVRT_CODE_END
}
