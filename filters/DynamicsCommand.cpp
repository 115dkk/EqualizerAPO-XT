/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "filters/DynamicsCommand.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <vector>

#include "parser/NumericText.h"
#include "text/WideString.h"

namespace
{
using std::wstring;

struct Setting
{
	const wchar_t* name = L"";
	// In lower case. The ratio may be written "3:1".
	const wchar_t* unit = L"";
	double* target = nullptr;
	bool seen = false;
};

std::vector<wstring> wordsOf(const wstring& text)
{
	std::vector<wstring> words;
	std::wistringstream stream(text);
	for (wstring word; stream >> word; )
		words.push_back(word);
	return words;
}

// Reads the settings into their targets and answers with what is wrong, or
// with nothing.
wstring readSettings(const std::vector<wstring>& words, std::vector<Setting>& settings)
{
	for (size_t i = 0; i < words.size(); i++)
	{
		const wstring key = text::toLower(words[i]);
		Setting* setting = nullptr;
		wstring names;
		for (Setting& candidate : settings)
		{
			names += (names.empty() ? L"" : L", ") + wstring(candidate.name);
			if (text::toLower(candidate.name) == key)
				setting = &candidate;
		}
		if (setting == nullptr)
			return L"unknown setting " + words[i] + L"; the settings are " + names;
		if (setting->seen)
			return wstring(setting->name) + L" appears more than once";
		setting->seen = true;

		const wstring value = i + 1 < words.size() ? words[++i] : wstring();
		const numeric_text::Number number = numeric_text::readNumber(value);
		const wstring attached = text::toLower(value.substr(number.length));
		if (number.length == 0 || (!attached.empty() && attached != setting->unit))
			return wstring(setting->name) + L" needs a number, not \"" + value + L"\"";
		*setting->target = number.value;
		if (attached.empty() && i + 1 < words.size() && text::toLower(words[i + 1]) == setting->unit)
			i++;
	}
	return {};
}
}

DynamicsCommand DynamicsCommand::defaults(bool limiter)
{
	DynamicsCommand command;
	command.limiter = limiter;
	if (limiter)
	{
		command.levelDb = -3;
		command.releaseMs = 70;
	}
	return command;
}

bool DynamicsCommand::parse(const wstring& command, const wstring& parameters, DynamicsCommand& result, wstring* error)
{
	wstring ignored;
	wstring& problem = error != nullptr ? *error : ignored;
	problem.clear();
	if (command != L"Compressor" && command != L"Limiter")
		return false;

	DynamicsCommand parsed = defaults(command == L"Limiter");
	std::vector<Setting> settings = {{parsed.limiter ? L"Ceiling" : L"Threshold", L"db", &parsed.levelDb}};
	if (!parsed.limiter)
	{
		settings.push_back({L"Ratio", L":1", &parsed.ratio});
		settings.push_back({L"Attack", L"ms", &parsed.attackMs});
	}
	settings.push_back({L"Release", L"ms", &parsed.releaseMs});

	problem = readSettings(wordsOf(parameters), settings);
	if (!problem.empty())
		return false;
	const Setting& level = settings.front();
	const double linear = std::pow(10.0, parsed.levelDb / 20.0);
	if (!level.seen)
		problem = wstring(level.name) + L" is missing, as in \"" + defaults(parsed.limiter).serialize() + L"\"";
	else if (!std::isfinite(linear) || linear <= 0)
		problem = wstring(level.name) + L" is out of range";
	else if (parsed.ratio < 1)
		problem = L"Ratio must be at least 1";
	else if (parsed.attackMs < 0)
		problem = L"Attack cannot be negative";
	else if (parsed.releaseMs < 0)
		problem = L"Release cannot be negative";
	if (!problem.empty())
		return false;
	result = parsed;
	return true;
}

wstring DynamicsCommand::serialize() const
{
	std::wostringstream out;
	out.imbue(std::locale::classic());
	out << std::setprecision(15) << (limiter ? L"Ceiling " : L"Threshold ") << levelDb << L" dB";
	if (!limiter)
		out << L" Ratio " << ratio << L" Attack " << attackMs << L" ms";
	out << L" Release " << releaseMs << L" ms";
	return out.str();
}
