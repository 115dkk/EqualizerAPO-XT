/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdlib>
#include <cwchar>
#include <locale.h>

namespace platform
{
inline double parseNarrowDouble(const char* value, char** end)
{
#ifdef _WIN32
	static const _locale_t locale = _create_locale(LC_NUMERIC, "C");
	return _strtod_l(value, end, locale);
#else
	static locale_t locale = newlocale(LC_NUMERIC_MASK, "C", nullptr);
	return strtod_l(value, end, locale);
#endif
}

inline double parseWideDouble(const wchar_t* value, wchar_t** end)
{
#ifdef _WIN32
	static const _locale_t locale = _create_locale(LC_NUMERIC, "C");
	return _wcstod_l(value, end, locale);
#else
	static locale_t locale = newlocale(LC_NUMERIC_MASK, "C", nullptr);
	return wcstod_l(value, end, locale);
#endif
}
}
