/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

// A card knob that turns a value from minimum to maximum on a logarithmic
// scale, in the 1000 steps the legacy dials used, so a turn covers the same
// musically useful range. A value outside the range pegs the knob at that end;
// the card keeps the real number.
struct LogKnobScale
{
	static constexpr int Steps = 1000;

	double minimum = 1.0;
	double maximum = 1.0;

	int stepOf(double value) const;
	double valueAt(int step) const;
};
