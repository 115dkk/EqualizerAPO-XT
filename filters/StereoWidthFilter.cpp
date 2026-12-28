/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/StereoWidthFilter.h"

#include <algorithm>
#include <cmath>

#include "filters/effects/EffectDesign.h"
#include "services/logging/Logging.h"

StereoWidthFilter::StereoWidthFilter(const StereoWidthCommand& settings)
	: sideGain((settings.widthPercent / 100.0 - 1.0) * 0.5), aboveHz(settings.aboveHz)
{
}

std::vector<std::wstring> StereoWidthFilter::initialize(float sampleRate, unsigned, std::vector<std::wstring> channelNames)
{
	const auto pairs = audio::channelPairs(channelNames);
	const auto section = aboveHz > 0.0 ? effects::highPass(aboveHz, sampleRate) : effects::Section{};
	if (pairs.empty())
		LogF(L"StereoWidth: no stereo pair in the selected channels; passing the signal through");
	else if (!std::isfinite(sideGain) || !section.stable())
		LogF(L"StereoWidth at %g Hz has unstable or non-finite coefficients; passing the signal through", static_cast<double>(sampleRate));
	else
		for (const auto& pair : pairs)
			states.push_back({pair, section});
	return channelNames;
}

void StereoWidthFilter::reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const
{
	for (const auto& state : states)
	{
		const auto [left, right] = state.pair;
		output[left] = output[right] = (std::max)(input[left], input[right]);
	}
}

#pragma AVRT_CODE_BEGIN
void StereoWidthFilter::process(double** output, double** input, unsigned frameCount)
{
	// In place: channels without a pair, including centre and LFE, stay dry.
	for (auto& state : states)
	{
		const auto [left, right] = state.pair;
		for (unsigned i = 0; i < frameCount; ++i)
		{
			const double l = input[left][i], r = input[right][i];
			const double side = aboveHz > 0.0 ? state.highPass.process(l - r) : l - r;
			const double difference = sideGain * side;
			output[left][i] = l + difference;
			output[right][i] = r - difference;
		}
	}
}
#pragma AVRT_CODE_END
