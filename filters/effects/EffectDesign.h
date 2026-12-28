/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <variant>

#include "filters/EffectCommands.h"
#include "filters/effects/ParallelTone.h"

namespace effects
{
using ToneCommand = std::variant<ContourCommand, BassShapeCommand, TrebleLiftCommand>;
Branches designTone(const ToneCommand& command, double rate);

// BassShape in two parts: what turns the phase of Punch, and the low end that
// is added.
struct BassDesign
{
	Branches steady;
	Branches boost;
};
BassDesign designBass(const BassShapeCommand& command, double rate);
Section highPass(double frequency, double rate);
Section highPass2(double frequency, double q, double rate);
}
