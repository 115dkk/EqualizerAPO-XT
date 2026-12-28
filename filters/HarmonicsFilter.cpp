/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/HarmonicsFilter.h"

#include "services/logging/Logging.h"

HarmonicsFilter::HarmonicsFilter(const HarmonicsCommand& settings) : command(settings)
{
}

std::vector<std::wstring> HarmonicsFilter::initialize(float sampleRate, unsigned, std::vector<std::wstring> channelNames)
{
	if (!processor.prepare(command, sampleRate, channelNames.size()))
		LogF(L"Harmonics at %g Hz has unstable or non-finite coefficients; passing the signal through", static_cast<double>(sampleRate));
	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void HarmonicsFilter::process(double** output, double** input, unsigned frameCount)
{
	processor.process(output, input, frameCount);
}
#pragma AVRT_CODE_END
