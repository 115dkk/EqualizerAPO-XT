/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "audio/ChannelPairs.h"

#include <algorithm>

namespace audio
{
std::vector<ChannelPair> channelPairs(const std::vector<std::wstring>& names)
{
	struct Speakers { const wchar_t* left; const wchar_t* right; };
	constexpr Speakers pairs[] = {
		{L"L", L"R"}, {L"SL", L"SR"}, {L"RL", L"RR"}, {L"TFL", L"TFR"}, {L"TRL", L"TRR"}
	};
	std::vector<ChannelPair> result;
	for (const auto& pair : pairs)
	{
		const auto left = std::find(names.begin(), names.end(), pair.left);
		const auto right = std::find(names.begin(), names.end(), pair.right);
		if (left != names.end() && right != names.end())
			result.push_back({static_cast<size_t>(left - names.begin()), static_cast<size_t>(right - names.begin())});
	}
	if (result.empty() && names.size() == 2)
		result.push_back({0, 1});
	return result;
}
}
