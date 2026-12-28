/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"

#include "DelayCommand.h"

#include <cstdio>
#include <sstream>

#include "parser/NumericText.h"
#include "text/WideString.h"

std::wstring DelayCommand::serialize() const
{
	// Ten significant digits, no trailing zeros: a delay of any practical length
	// keeps the decimals that place it between two samples. "%g" alone keeps six,
	// which moves 1000.1234 ms by a sixth of a sample.
	wchar_t buffer[64];
	swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%.10g", delay);

	std::wstring result(buffer);
	result += isMs ? L" ms" : L" samples";
	return result;
}

bool DelayCommand::parse(const std::wstring& parameters, DelayCommand& out)
{
	// Conversion to period as decimal mark, if needed
	std::wstring value = numeric_text::normalizeDecimalComma(parameters);

	double delay = -1;
	std::wstring unit;
	std::wstringstream stream(value);
	stream >> delay >> unit;

	if (delay < 0)
		return false;

	const std::wstring lowered = text::toLower(unit);
	if (lowered == L"ms")
	{
		out.delay = delay;
		out.isMs = true;
		return true;
	}
	if (lowered == L"samples")
	{
		out.delay = delay;
		out.isMs = false;
		return true;
	}
	return false;
}
