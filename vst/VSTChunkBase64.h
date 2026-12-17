/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

// The base64 text a VSTPlugin config line stores a plug-in chunk as. Shared by
// the VST2 and VST3 state code (VST2Instance.cpp, VST3Instance.State.cpp).

#pragma once

#include <limits>
#include <string>
#include "ChunkBase64.h"
#include <vector>

#include "platform/windows/Win32Resource.h"
#include <wincrypt.h>

namespace vstchunk
{
	inline bool decodeBase64(const std::wstring& encoded, std::vector<char>& decoded)
	{
		return decodeChunk(encoded, decoded);
	}

	inline bool encodeBase64(const void* data, size_t size, std::wstring& encoded)
	{
		if (size > (std::numeric_limits<DWORD>::max)())
			return false;

		const DWORD binarySize = static_cast<DWORD>(size);
		DWORD requiredLength = 0;
		if (CryptBinaryToStringW(
			static_cast<const BYTE*>(data),
			binarySize,
			CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
			NULL,
			&requiredLength) != TRUE)
		{
			return false;
		}

		std::vector<wchar_t> result(requiredLength);
		DWORD actualLength = requiredLength;
		if (requiredLength == 0 || CryptBinaryToStringW(
			static_cast<const BYTE*>(data),
			binarySize,
			CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
			result.data(),
			&actualLength) != TRUE)
		{
			return false;
		}

		encoded.assign(result.data());
		return true;
	}
}
