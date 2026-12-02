/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <cstddef>
#include <string>

namespace text
{
enum class FileEncoding { LocaleText, Utf8, Utf16LeBom };

class TextFileSink
{
public:
	virtual ~TextFileSink() = default;
	virtual size_t write(const char* bytes, size_t count) = 0;
	virtual bool close() = 0;
};

// Consumes and closes the sink, including after a short write. LocaleText
// matches a default-locale Windows wofstream (no BOM, LF becomes CRLF).
bool writeTextFile(TextFileSink& sink, const std::wstring& value, FileEncoding encoding);
bool writeTextFile(const std::wstring& path, const std::wstring& value, FileEncoding encoding);
}
