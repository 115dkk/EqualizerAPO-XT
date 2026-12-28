/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "LogKnobScale.h"

#include <algorithm>
#include <cmath>

int LogKnobScale::stepOf(double value) const
{
	if (value <= minimum)
		return 0;
	const int step = static_cast<int>(std::round(
		Steps * std::log(value / minimum) / std::log(maximum / minimum)));
	return std::clamp(step, 0, Steps);
}

double LogKnobScale::valueAt(int step) const
{
	return std::pow(maximum / minimum, step / static_cast<double>(Steps)) * minimum;
}
