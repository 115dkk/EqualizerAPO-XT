/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from DDALKKAK EQ (engine/core/Vital), Copyright (C) 2026 tetomikubobim.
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
Section highPass(double frequency, double rate);
Section highPass2(double frequency, double q, double rate);
}
