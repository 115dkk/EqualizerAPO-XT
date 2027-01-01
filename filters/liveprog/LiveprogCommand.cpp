/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "LiveprogCommand.h"
#include "parser/NumericText.h"
#include "text/WideString.h"

#include <regex>

using std::wregex;
using std::wsmatch;
using std::wstring;

namespace
{
// One key=value assignment after the script path. The key is a script
// variable name (letters, digits and underscores, not starting with a digit);
// the value is a config-line number with a decimal point or comma.
const wregex& parameterPattern()
{
	static const wregex pattern(L"(\\w+)\\s*=\\s*([-+0-9]+((\\.|,)[0-9]+)?)");
	return pattern;
}
}

wstring LiveprogCommand::serialize() const
{
	wstring path = scriptPath;
	if (path.find_first_of(L" \t") != wstring::npos)
		path = L"\"" + path + L"\"";

	wstring result = path;
	for (const auto& entry : parameterValues)
	{
		wchar_t valueText[64];
		swprintf(valueText, sizeof(valueText) / sizeof(valueText[0]), L"%g", entry.second);
		result += L" " + entry.first + L"=" + valueText;
	}
	return result;
}

bool LiveprogCommand::parse(const wstring& command, const wstring& parameters,
	LiveprogCommand& out, wstring* error)
{
	if (command != L"Liveprog")
		return false;

	auto fail = [error](const wchar_t* reason) {
		if (error != nullptr)
			*error = reason;
		return false;
	};

	wstring value = text::trim(parameters);

	// The script reference: quoted, or one token up to the next whitespace.
	wstring scriptPath;
	if (!value.empty() && value[0] == L'"')
	{
		const size_t endQuote = value.find(L'"', 1);
		if (endQuote == wstring::npos)
			return fail(L"the script path has an unterminated quote");
		scriptPath = value.substr(1, endQuote - 1);
		value = value.substr(endQuote + 1);
	}
	else
	{
		const size_t space = value.find_first_of(L" \t");
		if (space == wstring::npos)
		{
			scriptPath = value;
			value.clear();
		}
		else
		{
			scriptPath = value.substr(0, space);
			value = value.substr(space + 1);
		}
	}

	if (text::trim(scriptPath).empty())
		return fail(L"no script path given");

	// The rest of the line must be key=value assignments and nothing else, so
	// parse it positionally: each match has to start where the previous one
	// ended, which a global regex_search loop would silently skip over.
	std::vector<std::pair<wstring, double>> parameterValues;
	wsmatch match;
	wstring rest = text::trim(value);
	while (!rest.empty())
	{
		if (!regex_search(rest, match, parameterPattern(), std::regex_constants::match_continuous))
			return fail(L"unexpected text after the script path");
		const std::optional<double> parsed = numeric_text::parseNumber(match.str(2));
		if (!parsed)
			return fail(L"a parameter value is not a finite number");
		const wstring key = match.str(1);
		for (const auto& seen : parameterValues)
		{
			if (seen.first == key)
				return fail(L"a parameter is given twice");
		}
		parameterValues.emplace_back(key, *parsed);
		rest = text::trim(match.suffix().str());
	}

	out.scriptPath = text::trim(scriptPath);
	out.parameterValues = std::move(parameterValues);
	return true;
}
