/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace vstchunk
{
	bool decodeChunk(std::wstring_view encoded, std::vector<char>& decoded);
	bool decodeChunk(std::wstring_view encoded, std::vector<uint8_t>& decoded);
}
