/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/effects/BassCompressor.h"

#include <algorithm>
#include <cmath>
#include <span>

#include "dsp/SilentChannels.h"
#include "runtime/memory/AlignedMemory.h"

namespace effects
{
namespace
{
constexpr double KneeDb = 10.0;
constexpr double AttackSeconds = 0.010;
constexpr double ReleaseSeconds = 0.200;

double shareOfOneSample(double seconds, double rate)
{
	return 1.0 - std::exp(-1.0 / (seconds * rate));
}
}

bool BassCompressor::prepare(const BassDesign& design, double newAmount, double rate, size_t channelCount)
{
	const bool good = usable(design.steady) && usable(design.boost);
	channels.assign(channelCount, good ? design : BassDesign{});
	added.assign(channelCount * Chunk, 0.0);
	amount = std::clamp(newAmount, 0.0, 1.0);
	// More compression also begins earlier.
	thresholdDb = -12.0 - 28.0 * amount;
	attack = shareOfOneSample(AttackSeconds, rate);
	release = shareOfOneSample(ReleaseSeconds, rate);
	envelope = 0.0;
	return good;
}

#pragma AVRT_CODE_BEGIN
double BassCompressor::gainAt(double loudness) const noexcept
{
	const double over = 20.0 * std::log10(loudness + 1e-9) - thresholdDb;
	if (over <= -KneeDb / 2.0)
		return 1.0;
	const double bend = over + KneeDb / 2.0;
	const double excess = over < KneeDb / 2.0 ? bend * bend / (2.0 * KneeDb) : over;
	return std::pow(10.0, -amount * excess / 20.0);
}

void BassCompressor::process(double** output, double** input, unsigned frames) noexcept
{
	for (unsigned offset = 0; offset < frames; offset += Chunk)
	{
		const unsigned count = (std::min)(Chunk, frames - offset);
		for (size_t ch = 0; ch < channels.size(); ++ch)
		{
			const double* const in = input[ch];
			double* const out = output[ch];
			const auto boost = std::span(added).subspan(ch * Chunk, count);
			BassDesign& design = channels[ch];
			if (silence::isSkippable(&in[offset], count) && atRest(design.steady) && atRest(design.boost))
			{
				std::fill_n(&out[offset], count, 0.0);
				std::fill(boost.begin(), boost.end(), 0.0);
				continue;
			}
			for (unsigned i = 0; i < count; ++i)
			{
				const double dry = in[offset + i];
				boost[i] = addTo(0.0, design.boost, dry);
				out[offset + i] = addTo(dry, design.steady, dry);
			}
		}
		for (unsigned i = 0; i < count; ++i)
		{
			double peak = 0.0;
			for (size_t ch = 0; ch < channels.size(); ++ch)
				peak = (std::max)(peak, std::abs(added[ch * Chunk + i]));
			envelope += (peak > envelope ? attack : release) * (peak - envelope);
			if (envelope < 1e-30)
				envelope = 0.0;
			const double gain = gainAt(envelope);
			for (size_t ch = 0; ch < channels.size(); ++ch)
				output[ch][offset + i] += gain * added[ch * Chunk + i];
		}
	}
}
#pragma AVRT_CODE_END
}
