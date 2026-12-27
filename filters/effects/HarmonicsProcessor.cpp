/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/effects/HarmonicsProcessor.h"

#include <algorithm>
#include <cmath>

#include "dsp/SilentChannels.h"
#include "filters/effects/EffectDesign.h"

#include "runtime/memory/AlignedMemory.h"

namespace effects
{
bool HarmonicsProcessor::prepare(const HarmonicsCommand& command, double rate, size_t channelCount)
{
	oversampling = rate < 80000.0 ? 4 : rate < 170000.0 ? 2 : 1;
	Channel initial;
	if (command.fromHz > 0.0)
		initial.source = highPass2(command.fromHz, 0.291, rate);
	initial.dcBlock = highPass((std::max)(0.5 * command.fromHz, 20.0), rate * oversampling);
	amount = command.amountPercent / 100.0;
	drive = std::pow(10.0, command.driveDb / 20.0);
	if (!std::isfinite(amount) || !std::isfinite(drive) || !initial.source.stable() || !initial.dcBlock.stable())
	{
		channels.clear();
		return false;
	}
	channels.assign(channelCount, initial);
	return true;
}

#pragma AVRT_CODE_BEGIN
double HarmonicsProcessor::Channel::shape(double value) noexcept
{
	// The tanh addition formula reduces the normalized even part to
	// -B*t^2 / (k*(1-B^2*t^2)). One tanh, no subtraction of nearly equal
	// terms at low levels, and exactly zero for silence.
	constexpr double bias = 0.3363755443363322; // tanh(0.35)
	constexpr double steepness = 4.0;
	const double t = std::tanh(steepness * value);
	const double square = t * t;
	return dcBlock.process(-bias * square / (steepness * (1.0 - bias * bias * square)));
}

double HarmonicsProcessor::Channel::added(double input, unsigned factor) noexcept
{
	const double u = source.process(input);
	if (factor == 1)
		return shape(u);
	auto pair = first.up(u);
	for (double& sample : pair)
	{
		if (factor == 4)
		{
			auto inner = second.up(sample);
			for (double& value : inner)
				value = shape(value);
			sample = second.down(inner);
		}
		else
			sample = shape(sample);
	}
	return first.down(pair);
}

bool HarmonicsProcessor::Channel::atRest() const noexcept
{
	return source.atRest() && dcBlock.atRest() && first.atRest() && second.atRest();
}

void HarmonicsProcessor::process(double** output, double** input, unsigned frames) noexcept
{
	for (size_t ch = 0; ch < channels.size(); ++ch)
	{
		if (silence::isSkippable(input[ch], frames) && channels[ch].atRest())
		{
			if (output[ch] != input[ch])
				std::fill_n(output[ch], frames, 0.0);
			continue;
		}
		for (unsigned i = 0; i < frames; ++i)
		{
			const double dry = input[ch][i];
			output[ch][i] = dry + amount * channels[ch].added(drive * dry, oversampling);
		}
	}
}
#pragma AVRT_CODE_END
}
