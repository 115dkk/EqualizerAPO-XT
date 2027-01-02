/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/EffectCommands.h"
#include "filters/PreampCommand.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <string>

#include "parser/NumericText.h"
#include "text/WideString.h"

namespace
{
using std::wstring;

wstring number(double value)
{
	std::wostringstream stream;
	stream.imbue(std::locale::classic());
	stream << std::setprecision(10) << value;
	return stream.str();
}

bool fail(wstring* error, const wstring& reason)
{
	if (error)
		*error = reason;
	return false;
}

enum class Unit { Percent, Frequency, FrequencyOrZero, Decibel };

// One Key=value setting of a command and where its value goes. The name is
// spelled as serialize() writes it; lines match it in any case.
struct Setting
{
	const wchar_t* name;
	Unit unit;
	double* target;
};

bool readValue(const Setting& setting, wstring value, wstring* error)
{
	const wstring name = setting.name;
	double scale = 1.0;
	const wchar_t* expected = L" must be a finite frequency in Hz or kHz";
	if (setting.unit == Unit::Percent)
	{
		expected = L" must be a finite percentage";
		if (value.ends_with(L'%'))
			value.pop_back();
	}
	else if (setting.unit == Unit::Decibel)
	{
		expected = L" must be a finite number of dB";
		if (value.ends_with(L"db"))
			value.resize(value.size() - 2);
	}
	else if (value.ends_with(L"hz"))
	{
		value.resize(value.size() - 2);
		if (value.ends_with(L'k'))
		{
			value.pop_back();
			scale = 1000.0;
		}
	}
	const auto parsed = numeric_text::parseNumber(value);
	if (!parsed || !std::isfinite(*parsed * scale))
		return fail(error, name + expected);
	if (setting.unit == Unit::Frequency && *parsed <= 0.0)
		return fail(error, name + L" must be positive");
	if (setting.unit != Unit::Decibel && *parsed < 0.0)
		return fail(error, name + L" cannot be negative");
	*setting.target = *parsed * scale;
	return true;
}

// Reads a line's settings into their targets. A command whose only other
// setting is a word passes readWord, which answers whether it took the pair.
bool readSettings(const wstring& text, std::initializer_list<Setting> settings, wstring* error,
	const std::function<bool(const wstring& key, const wstring& value)>& readWord = nullptr)
{
	std::set<wstring> seen;
	std::wistringstream line(text);
	line.imbue(std::locale::classic());
	wstring token;
	while (line >> token)
	{
		const auto equals = token.find(L'=');
		if (equals == wstring::npos || equals == 0 || equals + 1 == token.size() || equals != token.rfind(L'='))
			return fail(error, L"expected whitespace-separated key=value settings");
		const wstring key = text::toLower(token.substr(0, equals));
		const wstring value = text::toLower(token.substr(equals + 1));
		if (!seen.insert(key).second)
			return fail(error, key + L" appears more than once");
		const auto setting = std::find_if(settings.begin(), settings.end(),
			[&key](const Setting& candidate) { return text::toLower(candidate.name) == key; });
		if (setting != settings.end())
		{
			if (!readValue(*setting, value, error))
				return false;
		}
		else if (!readWord || !readWord(key, value))
			return fail(error, L"unknown setting: " + token);
	}
	return true;
}

// The shape every parse() below shares: decline a foreign command without a
// reason, and replace out only by a line that was read completely.
template<class Command, class Read>
bool parseCommand(const wstring& command, const wchar_t* expected, Command& out, wstring* error, Read read)
{
	if (error)
		error->clear();
	if (command != expected)
		return false;
	Command parsed;
	if (!read(parsed))
		return false;
	out = parsed;
	return true;
}
}

bool ContourCommand::parse(const std::wstring& command, const std::wstring& text, ContourCommand& out, std::wstring* error)
{
	return parseCommand(command, L"Contour", out, error, [&](ContourCommand& parsed) {
		return readSettings(text, {{L"Amount", Unit::Percent, &parsed.amountPercent},
			{L"Frequency", Unit::Frequency, &parsed.frequencyHz}}, error);
	});
}

std::wstring ContourCommand::serialize() const
{
	return L"Amount=" + number(amountPercent) + L"% Frequency=" + number(frequencyHz) + L"Hz";
}

double BassShapeCommand::boostDb() const
{
	return (mode == Mode::Deep ? 21.4 : 14.6) * (amountPercent / 100.0);
}

bool BassShapeCommand::boostInRange() const
{
	return boostDb() <= PreampCommand::maximumDbGain;
}

bool BassShapeCommand::parse(const std::wstring& command, const std::wstring& text, BassShapeCommand& out, std::wstring* error)
{
	return parseCommand(command, L"BassShape", out, error, [&](BassShapeCommand& parsed) {
		bool knownMode = true;
		const auto readMode = [&](const std::wstring& key, const std::wstring& value) {
			if (key != L"mode")
				return false;
			knownMode = value == L"deep" || value == L"punch";
			parsed.mode = value == L"punch" ? Mode::Punch : Mode::Deep;
			return true;
		};
		if (!readSettings(text, {{L"Amount", Unit::Percent, &parsed.amountPercent},
			{L"Compression", Unit::Percent, &parsed.compressionPercent}}, error, readMode))
			return false;
		if (!knownMode)
			return fail(error, L"Mode must be Deep or Punch");
		if (!parsed.boostInRange())
			return fail(error, L"Bass boost must not exceed +" + number(PreampCommand::maximumDbGain) + L" dB");
		return true;
	});
}

std::wstring BassShapeCommand::serialize() const
{
	return (mode == Mode::Deep ? L"Mode=Deep Amount=" : L"Mode=Punch Amount=") + number(amountPercent) + L"%"
		+ (compressionPercent != 0.0 ? L" Compression=" + number(compressionPercent) + L"%" : L"");
}

bool TrebleLiftCommand::parse(const std::wstring& command, const std::wstring& text, TrebleLiftCommand& out, std::wstring* error)
{
	return parseCommand(command, L"TrebleLift", out, error, [&](TrebleLiftCommand& parsed) {
		return readSettings(text, {{L"Amount", Unit::Percent, &parsed.amountPercent},
			{L"Frequency", Unit::Frequency, &parsed.frequencyHz}}, error);
	});
}

std::wstring TrebleLiftCommand::serialize() const
{
	return L"Amount=" + number(amountPercent) + L"% Frequency=" + number(frequencyHz) + L"Hz";
}

bool HarmonicsCommand::parse(const std::wstring& command, const std::wstring& text, HarmonicsCommand& out, std::wstring* error)
{
	return parseCommand(command, L"Harmonics", out, error, [&](HarmonicsCommand& parsed) {
		return readSettings(text, {{L"Amount", Unit::Percent, &parsed.amountPercent},
			{L"Drive", Unit::Decibel, &parsed.driveDb},
			{L"From", Unit::FrequencyOrZero, &parsed.fromHz}}, error);
	});
}

std::wstring HarmonicsCommand::serialize() const
{
	return L"Amount=" + number(amountPercent) + L"% Drive=" + number(driveDb) + L"dB From=" + number(fromHz) + L"Hz";
}

bool StereoWidthCommand::parse(const std::wstring& command, const std::wstring& text, StereoWidthCommand& out, std::wstring* error)
{
	return parseCommand(command, L"StereoWidth", out, error, [&](StereoWidthCommand& parsed) {
		return readSettings(text, {{L"Width", Unit::Percent, &parsed.widthPercent},
			{L"Above", Unit::FrequencyOrZero, &parsed.aboveHz}}, error);
	});
}

std::wstring StereoWidthCommand::serialize() const
{
	return L"Width=" + number(widthPercent) + L"% Above=" + number(aboveHz) + L"Hz";
}
