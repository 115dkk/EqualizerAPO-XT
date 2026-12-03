/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "StateCodec.h"

#include <stdexcept>
#include <string_view>

namespace eapo::vst::isolated
{
std::vector<uint8_t> decodeState(const std::wstring& encoded)
{
	constexpr std::wstring_view alphabet = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	if (encoded.size() % 4 != 0)
		throw std::runtime_error("invalid base64 ChunkData");
	std::vector<uint8_t> result;
	result.reserve(encoded.size() / 4 * 3);
	for (size_t offset = 0; offset < encoded.size(); offset += 4)
	{
		uint32_t value = 0;
		unsigned padding = 0;
		for (unsigned index = 0; index < 4; ++index)
		{
			const wchar_t ch = encoded[offset + index];
			value <<= 6;
			if (ch == L'=' && index >= 2 && offset + 4 == encoded.size())
				++padding;
			else
			{
				const size_t digit = alphabet.find(ch);
				if (padding != 0 || digit == std::wstring_view::npos)
					throw std::runtime_error("invalid base64 ChunkData");
				value |= static_cast<uint32_t>(digit);
			}
		}
		if ((padding == 1 && (value & 0xff) != 0) || (padding == 2 && (value & 0xffff) != 0))
			throw std::runtime_error("invalid base64 ChunkData padding");
		result.push_back(static_cast<uint8_t>(value >> 16));
		if (padding < 2)
			result.push_back(static_cast<uint8_t>(value >> 8));
		if (padding == 0)
			result.push_back(static_cast<uint8_t>(value));
	}
	return result;
}

std::wstring encodeState(std::span<const uint8_t> bytes)
{
	constexpr wchar_t alphabet[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::wstring result;
	for (size_t offset = 0; offset < bytes.size(); offset += 3)
	{
		const size_t remaining = bytes.size() - offset;
		const uint32_t value = static_cast<uint32_t>(bytes[offset]) << 16
			| (remaining > 1 ? static_cast<uint32_t>(bytes[offset + 1]) << 8 : 0)
			| (remaining > 2 ? bytes[offset + 2] : 0);
		result.push_back(alphabet[(value >> 18) & 63]);
		result.push_back(alphabet[(value >> 12) & 63]);
		result.push_back(remaining > 1 ? alphabet[(value >> 6) & 63] : L'=');
		result.push_back(remaining > 2 ? alphabet[value & 63] : L'=');
	}
	return result;
}
}
