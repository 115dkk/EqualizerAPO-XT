/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "audio/ChannelPairs.h"

#include "audio/ChannelLayout.h"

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
		const size_t left = ChannelLayout::findName(pair.left, names);
		const size_t right = ChannelLayout::findName(pair.right, names);
		if (left != names.size() && right != names.size())
			result.push_back({left, right});
	}
	if (result.empty() && names.size() == 2)
		result.push_back({0, 1});
	return result;
}
}
