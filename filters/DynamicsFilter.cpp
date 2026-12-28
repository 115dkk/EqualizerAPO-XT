/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "DynamicsFilter.h"
#include "FilterFactoryRegistry.h"

#include "engine/FilterEngine.h"

#include <algorithm>
#include <cmath>

std::vector<std::wstring> DynamicsFilter::initialize(float sampleRate, unsigned, std::vector<std::wstring> channelNames)
{
	// The share of the way to the peak that the detector covers in one sample.
	const auto coefficient = [sampleRate](double ms) {
		return ms == 0 ? 1.0 : -std::expm1(-1000.0 / (sampleRate * ms));
	};
	channels = channelNames.size();
	threshold = std::pow(10.0, config.levelDb / 20.0);
	exponent = 1.0 - 1.0 / config.ratio;
	attack = config.limiter ? 1.0 : coefficient(config.attackMs);
	release = coefficient(config.releaseMs);
	envelope = 0;
	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void DynamicsFilter::process(double** output, double** input, unsigned frameCount)
{
	for (unsigned i = 0; i < frameCount; ++i)
	{
		// Read every selected channel before writing any of them, including in place.
		double peak = 0;
		for (size_t c = 0; c < channels; ++c)
		{
			const double magnitude = std::abs(input[c][i]);
			if (std::isfinite(magnitude) && magnitude > peak)
				peak = magnitude;
		}

		if (peak >= envelope)
			envelope = attack == 1.0 ? peak : envelope + attack * (peak - envelope);
		else
			envelope = release == 1.0 ? peak : envelope + release * (peak - envelope);
		if (envelope < 1e-30)
			envelope = 0;

		double gain = 1;
		if (envelope > threshold)
			gain = config.limiter ? threshold / envelope : std::pow(threshold / envelope, exponent);

		for (size_t c = 0; c < channels; ++c)
		{
			const double value = std::isfinite(input[c][i]) ? input[c][i] * gain : 0;
			output[c][i] = config.limiter ? std::clamp(value, -threshold, threshold) : value;
		}
	}
}
#pragma AVRT_CODE_END

LineOutcome DynamicsFilterFactory::createFilter(const std::wstring&, std::wstring& command, std::wstring& parameters)
{
	if (command != L"Compressor" && command != L"Limiter")
		return LineOutcome::notMine();
	DynamicsCommand config;
	std::wstring error;
	if (!DynamicsCommand::parse(command, parameters, config, &error))
		return LineOutcome::malformed(error);
	// The analysis sends one impulse through the configuration. Turned down by
	// these filters it would show every frequency lower than it is played.
	if (engine() != nullptr && engine()->isAnalysisMode())
		return LineOutcome::consumed();
	return LineOutcome::produced(singleFilter(makeFilter<DynamicsFilter>(config)));
}

REGISTER_FILTER_FACTORY(FilterFactoryPriority::Dynamics, DynamicsFilterFactory, L"Compressor", L"Limiter")
