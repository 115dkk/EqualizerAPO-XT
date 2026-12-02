/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2012 Jonas Thedering
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include "platform/SteadyClock.h"

class PrecisionTimer
{
	std::int64_t frequency = platform::steadyFrequency();
	std::int64_t startCount = 0;
public:
	void start() { startCount = platform::steadyTicks(); }
	double stop()
	{
		return static_cast<double>(platform::steadyTicks() - startCount)
			/ static_cast<double>(frequency);
	}
};
