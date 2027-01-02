/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2026  115dkk
*/

#include "stdafx.h"

#include <cmath>
#include <string_view>
#include <cstdlib>
#include <cwctype>

#include "parser/NumericText.h"
#include "platform/NumericLocale.h"

std::wstring numeric_text::normalizeDecimalComma(const std::wstring& value)
{
	std::wstring result = value;
	for (wchar_t& character : result)
	{
		if (character == L',')
			character = L'.';
	}
	return result;
}

double numeric_text::parseDouble(const std::wstring& value)
{
	return platform::parseWideDouble(value.c_str(), nullptr);
}

numeric_text::Number numeric_text::readNumber(const std::wstring& text)
{
	// Commas become points one for one, so a length measured in the
	// normalized text is a length in the original.
	const std::wstring normalized = normalizeDecimalComma(text);
	const wchar_t* begin = normalized.c_str();
	wchar_t* end = nullptr;
	const double value = platform::parseWideDouble(begin, &end);
	if (end == begin || !std::isfinite(value))
		return Number();

	// wcstod also takes "0x1p3", "inf" and "nan"; a config number is decimal,
	// and x, i and n appear in no decimal spelling.
	const std::wstring_view number(begin, end);
	for (wchar_t digit : number)
	{
		const wchar_t c = static_cast<wchar_t>(std::towlower(digit));
		if (c == L'x' || c == L'i' || c == L'n')
			return Number();
	}
	return Number{value, number.size()};
}

std::optional<double> numeric_text::parseNumber(const std::wstring& text)
{
	size_t first = 0;
	while (first < text.size() && std::iswspace(text[first]))
		first++;
	size_t last = text.size();
	while (last > first && std::iswspace(text[last - 1]))
		last--;
	if (first == last)
		return std::nullopt;

	const std::wstring trimmed = text.substr(first, last - first);
	const Number number = readNumber(trimmed);
	if (number.length != trimmed.size())
		return std::nullopt;
	return number.value;
}
