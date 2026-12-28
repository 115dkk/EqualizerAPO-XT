/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/effects/HalfBand.h"

#include "dsp/SilentChannels.h"
#include "runtime/memory/AlignedMemory.h"

namespace effects
{
namespace
{
// Vital HalfBand::Init, evaluated once for (10, 0.03) and (4, 0.14).
// The transition is a fraction of the higher sample rate, so the two
// designs are independent of the device rate. Every pole has |a| < 1.
constexpr double firstStage[] = {
	0.031327113221688296, 0.11795078693713297, 0.24130607206862256, 0.3795261350881629,
	0.5146071048523199, 0.6357299870289368, 0.7390099693699477, 0.8255622448847553,
	0.8995128035968614, 0.9667250877608745
};
constexpr double secondStage[] = {
	0.06367613562475817, 0.23697886649239014, 0.48622908089738065, 0.8023619140491421
};
}

HalfBand::HalfBand(Stage stage)
	: coefficients(stage == Stage::First ? std::span<const double>(firstStage) : std::span<const double>(secondStage))
{
}

#pragma AVRT_CODE_BEGIN
double HalfBand::path(History& history, size_t first, double value) const noexcept
{
	for (size_t i = first; i < coefficients.size(); i += 2)
	{
		const double y = (value - history.y[i]) * coefficients[i] + history.x[i];
		history.x[i] = value;
		history.y[i] = y;
		value = y;
	}
	return value;
}

HalfBand::Pair HalfBand::up(double input) noexcept
{
	return {path(interpolation, 0, input), path(interpolation, 1, input)};
}

double HalfBand::down(Pair input) noexcept
{
	return 0.5 * (path(decimation, 0, input[1]) + path(decimation, 1, input[0]));
}

bool HalfBand::atRest() const noexcept
{
	const auto quiet = [](const History& history) {
		return silence::isDigital(history.x.data(), history.x.size())
			&& silence::isDigital(history.y.data(), history.y.size());
	};
	return quiet(interpolation) && quiet(decimation);
}
#pragma AVRT_CODE_END
}
