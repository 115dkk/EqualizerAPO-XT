/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "DynamicsFilter.h"
#include "FilterFactoryRegistry.h"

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
	if (!DynamicsCommand::parse(command, parameters, config))
		return LineOutcome::malformed(command == L"Limiter"
			? L"Expected Ceiling <level> dB [Release <ms> ms]. Release must be nonnegative (default 70 ms)."
			: L"Expected Threshold <level> dB [Ratio <ratio>] [Attack <ms> ms] [Release <ms> ms]. "
			  L"Ratio must be at least 1 and times nonnegative (defaults 3, 3 ms, 120 ms).");
	return LineOutcome::produced(singleFilter(makeFilter<DynamicsFilter>(config)));
}

REGISTER_FILTER_FACTORY(FilterFactoryPriority::Dynamics, DynamicsFilterFactory, L"Compressor", L"Limiter")
