/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace effects
{
// Normalized coefficients and transposed direct-form II state. The default
// section is the identity; only prepared, stable sections process samples.
struct Section
{
	double b0 = 1.0, b1 = 0.0, b2 = 0.0;
	double a1 = 0.0, a2 = 0.0;
	double z1 = 0.0, z2 = 0.0;

	bool stable() const;
	double process(double input) noexcept;
	bool atRest() const noexcept {return z1 == 0.0 && z2 == 0.0;}
};

struct Branch
{
	double gain;
	Section first;
	std::optional<Section> second = std::nullopt;
};

using Branches = std::vector<Branch>;

// Every coefficient is stable and every gain finite.
bool usable(const Branches& branches);
bool atRest(const Branches& branches) noexcept;
// Runs one sample of the signal through the branches and adds them to start.
double addTo(double start, Branches& branches, double dry) noexcept;

class ParallelTone
{
public:
	bool prepare(const Branches& design, size_t channelCount);
	void process(double** output, double** input, unsigned frames) noexcept;

private:
	std::vector<Branches> channels;
};
}
