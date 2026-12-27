/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include <limits>

#include "dsp/KaiserWindow.h"

double besselI0(double x)
{
	const double factor = x * x / 4;
	double sum = 1;
	double term = 1;
	for (double i = 1; term > sum * std::numeric_limits<double>::epsilon(); ++i)
	{
		term *= factor / (i * i);
		sum += term;
	}
	return sum;
}
