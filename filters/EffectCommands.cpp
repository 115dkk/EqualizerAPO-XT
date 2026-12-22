/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from DDALKKAK EQ (engine/core/Vital), Copyright (C) 2026 tetomikubobim.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/EffectCommands.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <type_traits>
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

bool readValue(const wstring& key, wstring value, double& target, wstring* error)
{
	const bool percent = key == L"amount" || key == L"width";
	double scale = 1.0;
	if (percent && value.ends_with(L'%'))
		value.pop_back();
	else if (!percent && value.ends_with(L"hz"))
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
		return fail(error, key + (percent ? L" must be a finite percentage" : L" must be a finite frequency in Hz or kHz"));
	if (key == L"frequency" && *parsed <= 0.0)
		return fail(error, L"Frequency must be positive");
	if (*parsed < 0.0)
		return fail(error, key + L" cannot be negative");
	target = *parsed * scale;
	return true;
}

// Each command has a percentage and either a frequency or the bass mode.
// Parse into a fresh command, so missing fields keep defaults and a bad
// line never leaves a caller with a mixture of old and new settings.
template<class Command>
bool parseSettings(const wstring& command, const wchar_t* expected, const wstring& text,
	Command& out, wstring* error, const wchar_t* percentKey, double Command::*percent,
	const wchar_t* otherKey, auto other)
{
	if (error)
		error->clear();
	if (command != expected)
		return false;
	Command parsed;
	bool havePercent = false, haveOther = false;
	std::wistringstream settings(text);
	settings.imbue(std::locale::classic());
	wstring token;
	while (settings >> token)
	{
		const auto equals = token.find(L'=');
		if (equals == wstring::npos || equals == 0 || equals + 1 == token.size() || equals != token.rfind(L'='))
			return fail(error, L"expected whitespace-separated key=value settings");
		const wstring key = text::toLower(token.substr(0, equals));
		const wstring value = text::toLower(token.substr(equals + 1));
		if (key != percentKey && key != otherKey)
			return fail(error, L"unknown setting: " + key);
		bool& seen = key == percentKey ? havePercent : haveOther;
		if (seen)
			return fail(error, key + L" appears more than once");
		seen = true;
		if (key == percentKey)
		{
			if (!readValue(key, value, parsed.*percent, error))
				return false;
		}
		else if constexpr (std::is_same_v<Command, BassShapeCommand>)
		{
			if (value == L"deep")
				parsed.*other = BassShapeCommand::Mode::Deep;
			else if (value == L"punch")
				parsed.*other = BassShapeCommand::Mode::Punch;
			else
				return fail(error, L"Mode must be Deep or Punch");
		}
		else if (!readValue(key, value, parsed.*other, error))
			return false;
	}
	out = parsed;
	return true;
}
}

bool ContourCommand::parse(const std::wstring& command, const std::wstring& text, ContourCommand& out, std::wstring* error)
{
	return parseSettings(command, L"Contour", text, out, error, L"amount", &ContourCommand::amountPercent,
		L"frequency", &ContourCommand::frequencyHz);
}

std::wstring ContourCommand::serialize() const
{
	return L"Amount=" + number(amountPercent) + L"% Frequency=" + number(frequencyHz) + L"Hz";
}

bool BassShapeCommand::parse(const std::wstring& command, const std::wstring& text, BassShapeCommand& out, std::wstring* error)
{
	return parseSettings(command, L"BassShape", text, out, error, L"amount", &BassShapeCommand::amountPercent,
		L"mode", &BassShapeCommand::mode);
}

std::wstring BassShapeCommand::serialize() const
{
	return (mode == Mode::Deep ? L"Mode=Deep Amount=" : L"Mode=Punch Amount=") + number(amountPercent) + L"%";
}

bool TrebleLiftCommand::parse(const std::wstring& command, const std::wstring& text, TrebleLiftCommand& out, std::wstring* error)
{
	return parseSettings(command, L"TrebleLift", text, out, error, L"amount", &TrebleLiftCommand::amountPercent,
		L"frequency", &TrebleLiftCommand::frequencyHz);
}

std::wstring TrebleLiftCommand::serialize() const
{
	return L"Amount=" + number(amountPercent) + L"% Frequency=" + number(frequencyHz) + L"Hz";
}

bool HarmonicsCommand::parse(const std::wstring& command, const std::wstring& text, HarmonicsCommand& out, std::wstring* error)
{
	return parseSettings(command, L"Harmonics", text, out, error, L"amount", &HarmonicsCommand::amountPercent,
		L"from", &HarmonicsCommand::fromHz);
}

std::wstring HarmonicsCommand::serialize() const
{
	return L"Amount=" + number(amountPercent) + L"% From=" + number(fromHz) + L"Hz";
}

bool StereoWidthCommand::parse(const std::wstring& command, const std::wstring& text, StereoWidthCommand& out, std::wstring* error)
{
	return parseSettings(command, L"StereoWidth", text, out, error, L"width", &StereoWidthCommand::widthPercent,
		L"above", &StereoWidthCommand::aboveHz);
}

std::wstring StereoWidthCommand::serialize() const
{
	return L"Width=" + number(widthPercent) + L"% Above=" + number(aboveHz) + L"Hz";
}
