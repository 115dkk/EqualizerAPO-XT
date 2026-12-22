/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace audio
{
struct ChannelPair
{
	size_t left, right;
};

// Match exact speaker names, without the side/rear aliases used in config
// lines. A selection of two otherwise unmatched channels is a virtual pair.
std::vector<ChannelPair> channelPairs(const std::vector<std::wstring>& names);
}
