/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/CompressedBassFilter.h"

#include "services/logging/Logging.h"

CompressedBassFilter::CompressedBassFilter(const BassShapeCommand& settings) : command(settings)
{
}

std::vector<std::wstring> CompressedBassFilter::initialize(float sampleRate, unsigned, std::vector<std::wstring> channelNames)
{
	if (!bass.prepare(effects::designBass(command, sampleRate), command.compressionPercent / 100.0, sampleRate, channelNames.size()))
		LogF(L"BassShape at %g Hz has unstable or non-finite coefficients; passing the signal through", static_cast<double>(sampleRate));
	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void CompressedBassFilter::process(double** output, double** input, unsigned frameCount)
{
	bass.process(output, input, frameCount);
}
#pragma AVRT_CODE_END
