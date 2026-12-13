/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace eapo::spatial
{
	struct Speaker
	{
		std::wstring name;
		double azimuthDeg = 0.0; // Front is zero, positive to the right.
		double elevationDeg = 0.0; // Ear level is zero, positive upwards.
	};

	class SpeakerLayout
	{
	public:
		static constexpr size_t maxSpeakers = 32;
		static constexpr size_t npos = static_cast<size_t>(-1);

		// Throws std::invalid_argument for invalid counts, names or angles.
		explicit SpeakerLayout(std::vector<Speaker> speakers);
		size_t size() const noexcept;
		const Speaker& operator[](size_t index) const noexcept;
		// ASCII case-insensitive. Both lookups return npos when absent.
		size_t find(std::wstring_view name) const noexcept;
		size_t lfe() const noexcept;

	private:
		std::vector<Speaker> speakers_;
		size_t lfe_ = npos;
	};
}
