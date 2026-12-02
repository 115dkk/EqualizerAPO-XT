/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ConvolutionFileInfo.h"

double ConvolutionFileInfo::durationMilliseconds(std::int64_t frames, int sampleRate)
{
	// libsndfile can report no sample rate; every editor keeps that readout
	// finite instead of dividing by zero (audit #566 TD-40).
	if (sampleRate <= 0)
		return 0.0;
	return static_cast<double>(frames) * 1000.0 / sampleRate;
}
