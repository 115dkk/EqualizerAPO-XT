/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace eapo::vst::isolated
{
// The config line's ChunkData: standard base64 of the bytes saveState() returned.
// Invalid input throws std::runtime_error.
std::vector<uint8_t> decodeState(const std::wstring& encoded);
std::wstring encodeState(std::span<const uint8_t> bytes);
}
