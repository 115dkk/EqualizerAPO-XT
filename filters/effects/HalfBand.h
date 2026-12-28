/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <cstddef>
#include <span>

namespace effects
{
// One 2:1 stage. Interpolation and decimation have separate histories.
class HalfBand
{
public:
	enum class Stage { First, Second };
	explicit HalfBand(Stage stage);
	using Pair = std::array<double, 2>;
	Pair up(double input) noexcept;
	double down(Pair input) noexcept;
	bool atRest() const noexcept;

private:
	struct History
	{
		std::array<double, 10> x{}, y{};
	};
	double path(History& history, size_t first, double value) const noexcept;
	std::span<const double> coefficients;
	History interpolation, decimation;
};
}
