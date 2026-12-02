/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>

namespace ConvolutionFileInfo
{
double durationMilliseconds(std::int64_t frames, int sampleRate);
}
