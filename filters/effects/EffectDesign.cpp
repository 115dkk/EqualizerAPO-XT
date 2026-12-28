/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/effects/EffectDesign.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "filters/BiQuad.h"

namespace effects
{
namespace
{
Section rbj(BiQuad::Type type, double frequency, double q, double rate)
{
	const BiQuad section(type, 0.0, (std::min)(frequency, 0.45 * rate), rate, q, false);
	double coefficients[4], b0;
	section.getCoefficients(coefficients, b0);
	return {b0, coefficients[0], coefficients[1], coefficients[2], coefficients[3]};
}

Section onePole(bool high, double frequency, double rate)
{
	const double t = std::tan(std::numbers::pi * (std::min)(frequency, 0.45 * rate) / rate);
	const double b0 = (high ? 1.0 : t) / (1.0 + t);
	return {b0, high ? -b0 : b0, 0.0, (t - 1.0) / (1.0 + t)};
}

Branches design(const ContourCommand& command, double rate)
{
	const double a = command.amountPercent / 100.0;
	// Continue the power law above 8 kHz too. A warp about 16 kHz is
	// undefined when that reference is beyond the device's Nyquist limit.
	const double fm = 1100.0 * std::pow(command.frequencyHz / 1000.0, 0.8);
	return {{-0.294 * a, highPass2(36.7, 0.804, rate)},
		{-0.271 * a, highPass(2300.0, rate)}, {1.123 * a, highPass2(fm, 0.291, rate)}};
}

Branches design(const BassShapeCommand& command, double rate)
{
	BassDesign parts = designBass(command, rate);
	if (parts.steady.empty())
		return parts.boost;
	// Punch's low-pass carries the boost and a steady part. One branch with
	// both gains does the work of two.
	parts.steady.back().gain += parts.boost.back().gain;
	return parts.steady;
}

Branches design(const TrebleLiftCommand& command, double rate)
{
	return {{1.5 * (command.amountPercent / 100.0), highPass2(command.frequencyHz, 1.0, rate)}};
}
}

BassDesign designBass(const BassShapeCommand& command, double rate)
{
	const double a = command.amountPercent / 100.0;
	if (command.mode == BassShapeCommand::Mode::Deep)
	{
		const double gain = std::pow(10.0, 21.4 * a / 20.0) - 1.0;
		const Section band = rbj(BiQuad::BAND_PASS, 52.9, 0.69, rate);
		return {{}, {{gain * 0.356, band}, {gain, band, onePole(false, 87.7, rate)}}};
	}
	// A nonzero Punch setting tends to an all-pass at low amounts. The
	// factory consumes exactly zero before this design is requested.
	const Section band = rbj(BiQuad::BAND_PASS, 51.6, 0.85, rate);
	const Section low = onePole(false, 486.0, rate);
	const double m = 5.07 * (std::min)(1.0, a / 0.2);
	const double gain = std::pow(10.0, 14.6 * a / 20.0) - 1.0;
	return {{{m - 2.0, band}, {-m, band, low}}, {{-gain, band, low}}};
}

Section highPass(double frequency, double rate)
{
	return onePole(true, frequency, rate);
}

Section highPass2(double frequency, double q, double rate)
{
	return rbj(BiQuad::HIGH_PASS, frequency, q, rate);
}

Branches designTone(const ToneCommand& command, double rate)
{
	return std::visit([rate](const auto& settings) { return design(settings, rate); }, command);
}
}
