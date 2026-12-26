/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

// The zeroth-order modified Bessel function of the first kind, to double
// precision. A Kaiser window at distance r (0 centre, 1 edge) is
// besselI0(beta * sqrt(1 - r * r)) / besselI0(beta).
double besselI0(double x);
