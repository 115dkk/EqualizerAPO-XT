/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <span>
#include <vector>

#include "spatial/SpeakerLayout.h"

namespace eapo::spatial
{
	class VbapTable
	{
	public:
		// Throws std::invalid_argument if the layout cannot be triangulated.
		explicit VbapTable(const SpeakerLayout& layout);
		// Right, front, up; zero length means front. Overwrites exactly
		// layout.size() gains at constant power. LFE is never a target.
		void pan(const std::array<double, 3>& direction, std::span<double> gains) const noexcept;
		size_t triangleCount() const noexcept;

	private:
		using Vector = std::array<double, 3>;
		struct Point
		{
			Vector unit{};
			size_t speaker = SpeakerLayout::npos; // Virtual nadir or fan centre.
			std::vector<size_t> fan;
		};
		struct Triangle
		{
			std::array<size_t, 3> points{};
			std::array<Vector, 3> inverse{};
		};

		void addTriangle(size_t i, size_t j, size_t k);
		void addFan(std::vector<size_t>& ring, const Vector& normal);
		std::vector<Point> points_;
		std::vector<Triangle> triangles_;
	};
}
