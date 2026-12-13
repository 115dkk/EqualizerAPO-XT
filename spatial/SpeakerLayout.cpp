/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"

#include "spatial/SpeakerLayout.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace eapo::spatial
{
	namespace
	{
		wchar_t lowerAscii(wchar_t ch) noexcept
		{
			return ch >= L'A' && ch <= L'Z' ? static_cast<wchar_t>(ch + (L'a' - L'A')) : ch;
		}
	}

	SpeakerLayout::SpeakerLayout(std::vector<Speaker> speakers)
		: speakers_(std::move(speakers))
	{
		if (size() < 4 || size() > maxSpeakers)
			throw std::invalid_argument("A layout needs 4 to 32 speakers");
		for (size_t i = 0; i < size(); ++i)
		{
			const Speaker& speaker = speakers_[i];
			if (speaker.name.empty() || find(speaker.name) != i)
				throw std::invalid_argument("Speaker names must be nonempty and unique");
			if (!std::isfinite(speaker.azimuthDeg) || !std::isfinite(speaker.elevationDeg))
				throw std::invalid_argument("Speaker angles must be finite");
		}
		lfe_ = find(L"LFE");
	}

	size_t SpeakerLayout::size() const noexcept
	{
		return speakers_.size();
	}

	const Speaker& SpeakerLayout::operator[](size_t index) const noexcept
	{
		return speakers_[index];
	}

	size_t SpeakerLayout::find(std::wstring_view name) const noexcept
	{
		for (size_t i = 0; i < size(); ++i)
		{
			const auto& candidate = speakers_[i].name;
			if (std::equal(candidate.begin(), candidate.end(), name.begin(), name.end(),
				[](wchar_t a, wchar_t b) noexcept { return lowerAscii(a) == lowerAscii(b); }))
				return i;
		}
		return npos;
	}

	size_t SpeakerLayout::lfe() const noexcept
	{
		return lfe_;
	}
}
