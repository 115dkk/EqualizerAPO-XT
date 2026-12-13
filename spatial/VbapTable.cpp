/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"

#include "spatial/VbapTable.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace eapo::spatial
{
	namespace
	{
		using Vec3 = std::array<double, 3>;
		constexpr double geometryEpsilon = 1e-9; // Zero lengths, singular bases and hull side tests.
		constexpr double planeEpsilon = 1e-6; // Merge faces with matching normals and offsets.
		constexpr double minimumGain = -1e-3; // Allow roundoff at a triangle edge before falling back.

		Vec3 unitFromAngles(const Speaker& speaker) noexcept
		{
			const double az = speaker.azimuthDeg * std::numbers::pi / 180.0;
			const double el = speaker.elevationDeg * std::numbers::pi / 180.0;
			return {std::sin(az) * std::cos(el), std::cos(az) * std::cos(el), std::sin(el)};
		}

		double dot(const Vec3& a, const Vec3& b) noexcept
		{
			return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
		}

		Vec3 difference(const Vec3& a, const Vec3& b) noexcept
		{
			return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
		}

		Vec3 cross(const Vec3& a, const Vec3& b) noexcept
		{
			return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
		}

		bool normalize(Vec3& v) noexcept
		{
			const double length = std::sqrt(dot(v, v));
			if (!(length >= geometryEpsilon))
				return false;
			for (double& component : v)
				component /= length;
			return true;
		}

		struct Plane
		{
			Vec3 normal{};
			double offset = 0.0;
			std::vector<size_t> ring;
		};
	}

	VbapTable::VbapTable(const SpeakerLayout& layout)
	{
		double lowest = 90.0;
		for (size_t i = 0; i < layout.size(); ++i)
		{
			if (i == layout.lfe())
				continue;
			points_.push_back({unitFromAngles(layout[i]), i, {}});
			lowest = (std::min)(lowest, layout[i].elevationDeg);
		}
		if (lowest > -60.0)
			points_.push_back({{0.0, 0.0, -1.0}, SpeakerLayout::npos, {}});

		// Each supporting plane can be found by more than one triple. Collect
		// its vertices once, before adding any fan centres to the point set.
		std::vector<Plane> planes;
		const size_t count = points_.size();
		for (size_t i = 0; i < count; ++i)
		{
			const Vector& origin = points_[i].unit;
			for (size_t j = i + 1; j < count; ++j)
			{
				const Vector edge = difference(points_[j].unit, origin);
				for (size_t k = j + 1; k < count; ++k)
				{
					Vector normal = cross(edge, difference(points_[k].unit, origin));
					if (!normalize(normal))
						continue;
					if (dot(normal, origin) < 0.0)
					{
						for (double& component : normal)
							component = -component;
					}
					bool face = true;
					for (size_t m = 0; m < count; ++m)
					{
						if (m != i && m != j && m != k && dot(normal, difference(points_[m].unit, origin)) > geometryEpsilon)
						{
							face = false;
							break;
						}
					}
					if (!face)
						continue;

					const double offset = dot(normal, origin);
					const auto match = std::find_if(planes.begin(), planes.end(), [&](const Plane& plane) {
						const Vector delta = difference(plane.normal, normal);
						return std::sqrt(dot(delta, delta)) < planeEpsilon && std::abs(plane.offset - offset) < planeEpsilon;
					});
					if (match == planes.end())
						planes.push_back({normal, offset, {i, j, k}});
					else
					{
						auto& ring = match->ring;
						for (size_t point : {i, j, k})
						{
							if (std::find(ring.begin(), ring.end(), point) == ring.end())
								ring.push_back(point);
						}
					}
				}
			}
		}
		for (Plane& plane : planes)
		{
			if (plane.ring.size() == 3)
				addTriangle(plane.ring[0], plane.ring[1], plane.ring[2]);
			else
				addFan(plane.ring, plane.normal);
		}
		if (triangles_.empty())
			throw std::invalid_argument("VBAP triangulation failed");
	}

	void VbapTable::addTriangle(size_t i, size_t j, size_t k)
	{
		const Vector& a = points_[i].unit;
		const Vector& b = points_[j].unit;
		const Vector& c = points_[k].unit;
		const double determinant = dot(a, cross(b, c));
		if (std::abs(determinant) < geometryEpsilon)
			return;
		Triangle triangle{{i, j, k}, {cross(b, c), cross(c, a), cross(a, b)}};
		for (Vector& row : triangle.inverse)
		{
			for (double& component : row)
				component /= determinant;
		}
		triangles_.push_back(triangle);
	}

	void VbapTable::addFan(std::vector<size_t>& ring, const Vector& normal)
	{
		Point centre;
		for (size_t index : ring)
		{
			const Point& point = points_[index];
			for (size_t c = 0; c < 3; ++c)
				centre.unit[c] += point.unit[c];
			if (point.speaker != SpeakerLayout::npos)
				centre.fan.push_back(point.speaker);
		}
		if (!normalize(centre.unit))
			return;

		const Vector axis = std::abs(normal[0]) < 0.9 ? Vector{1, 0, 0} : Vector{0, 1, 0};
		Vector ea = cross(normal, axis);
		normalize(ea);
		const Vector eb = cross(normal, ea);
		const auto angle = [&](size_t index) {
			const Vector delta = difference(points_[index].unit, centre.unit);
			return std::atan2(dot(delta, eb), dot(delta, ea));
		};
		std::sort(ring.begin(), ring.end(), [&](size_t a, size_t b) { return angle(a) < angle(b); });
		const size_t ci = points_.size();
		points_.push_back(std::move(centre));
		for (size_t i = 0; i < ring.size(); ++i)
			addTriangle(ci, ring[i], ring[(i + 1) % ring.size()]);
	}

	void VbapTable::pan(const std::array<double, 3>& direction, std::span<double> gains) const noexcept
	{
		Vector d = direction;
		if (!normalize(d))
			d = {0, 1, 0};
		std::fill(gains.begin(), gains.end(), 0.0);
		const Triangle* best = nullptr;
		Vector bestGains{};
		double bestMinimum = -1e9;
		for (const Triangle& triangle : triangles_)
		{
			Vector g{};
			for (size_t i = 0; i < 3; ++i)
				g[i] = dot(d, triangle.inverse[i]);
			const double low = (std::min)({g[0], g[1], g[2]});
			if (low > bestMinimum)
			{
				bestMinimum = low;
				best = &triangle;
				bestGains = g;
			}
		}
		if (!best || bestMinimum < minimumGain)
		{
			double closest = -2.0;
			size_t nearest = SpeakerLayout::npos;
			for (const Point& point : points_)
			{
				if (point.speaker == SpeakerLayout::npos)
					continue;
				const double similarity = dot(point.unit, d);
				if (similarity > closest)
				{
					closest = similarity;
					nearest = point.speaker;
				}
			}
			if (nearest != SpeakerLayout::npos)
				gains[nearest] = 1.0;
			return;
		}

		for (size_t i = 0; i < 3; ++i)
		{
			const Point& point = points_[best->points[i]];
			const double gain = bestGains[i];
			if (gain <= 0.0)
				continue;
			if (point.speaker != SpeakerLayout::npos)
				gains[point.speaker] += gain;
			else if (!point.fan.empty())
			{
				const double share = gain / std::sqrt(static_cast<double>(point.fan.size()));
				for (size_t speaker : point.fan)
					gains[speaker] += share;
			}
		}
		double power = 0.0;
		for (double gain : gains)
			power += gain * gain;
		if (power <= 0.0)
		{
			// At the virtual nadir only, use the first real vertex.
			for (size_t index : best->points)
			{
				const size_t speaker = points_[index].speaker;
				if (speaker != SpeakerLayout::npos)
				{
					gains[speaker] = 1.0;
					break;
				}
			}
			return;
		}
		const double scale = 1.0 / std::sqrt(power);
		for (double& gain : gains)
			gain *= scale;
	}

	size_t VbapTable::triangleCount() const noexcept
	{
		return triangles_.size();
	}
}
