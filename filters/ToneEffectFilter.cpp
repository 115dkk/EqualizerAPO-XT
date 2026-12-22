/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/ToneEffectFilter.h"

#include "services/logging/Logging.h"

ToneEffectFilter::ToneEffectFilter(const effects::ToneCommand& settings) : command(settings)
{
}

std::vector<std::wstring> ToneEffectFilter::initialize(float sampleRate, unsigned, std::vector<std::wstring> channelNames)
{
	if (!tone.prepare(effects::designTone(command, sampleRate), channelNames.size()))
		LogF(L"Tone effect at %g Hz has unstable or non-finite coefficients; passing the signal through", static_cast<double>(sampleRate));
	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void ToneEffectFilter::process(double** output, double** input, unsigned frameCount)
{
	tone.process(output, input, frameCount);
}
#pragma AVRT_CODE_END
