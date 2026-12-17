/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "ChunkBase64.h"

namespace
{
bool whitespace(wchar_t value)
{
	return value == L' ' || value == L'\r' || value == L'\n' || value == L'\t';
}

int digit(wchar_t value, bool url)
{
	if (value >= L'A' && value <= L'Z')
		return value - L'A';
	if (value >= L'a' && value <= L'z')
		return value - L'a' + 26;
	if (value >= L'0' && value <= L'9')
		return value - L'0' + 52;
	if (value == (url ? L'-' : L'+'))
		return 62;
	if (value == (url ? L'_' : L'/'))
		return 63;
	return -1;
}

template<class Byte>
bool decode(std::wstring_view encoded, std::vector<Byte>& decoded)
{
	// CryptStringToBinary accepts even one base64 digit and invents a byte.
	// testStateRestoreFailureIsReported truncates a chunk to that impossible
	// final quantum; report it instead of handing defaults to the plugin
	// (audit #467 TD-36). Unpadded two/three-digit tails remain accepted.
	size_t digits = 0;
	bool url = true;
	for (wchar_t value : encoded)
	{
		if (whitespace(value))
			continue;
		if (digit(value, true) < 0)
			url = false;
		if (value == L'=')
			break;
		++digits;
	}
	encoded = encoded.substr(0, encoded.find(L'\0'));
	if (encoded.empty() || digits % 4 == 1)
		return false;

	// audit #669 TD-134: Windows accepts unpadded URL-safe text, or the
	// standard alphabet with a suffix after a complete or padded quartet.
	std::vector<Byte> result;
	result.reserve(digits / 4 * 3 + 2);
	unsigned bits = 0;
	unsigned pending = 0;
	bool needsPadding = false;
	for (wchar_t value : encoded)
	{
		if (whitespace(value))
			continue;
		if (needsPadding)
		{
			if (value != L'=')
				return false;
			needsPadding = false;
			break;
		}
		const int next = digit(value, url);
		if (next < 0)
		{
			if (pending == 0 && !result.empty())
				break;
			if (value != L'=' || (pending != 4 && pending != 2))
				return false;
			if (pending == 2)
				break;
			needsPadding = true;
			continue;
		}
		bits = (bits << 6) | static_cast<unsigned>(next);
		pending += 6;
		if (pending >= 8)
		{
			pending -= 8;
			result.push_back(static_cast<Byte>(bits >> pending));
		}
	}
	if (needsPadding)
		return false;
	decoded.swap(result);
	return true;
}
}

bool vstchunk::decodeChunk(std::wstring_view encoded, std::vector<uint8_t>& decoded)
{
	return decode(encoded, decoded);
}

bool vstchunk::decodeChunk(std::wstring_view encoded, std::vector<char>& decoded)
{
	return decode(encoded, decoded);
}
