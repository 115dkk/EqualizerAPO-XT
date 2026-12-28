/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "parser/NumericText.h"
#include "text/WideString.h"
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

struct DynamicsCommand
{
	bool limiter = false;
	double levelDb = -16;
	double ratio = 3;
	double attackMs = 3;
	double releaseMs = 120;

	static bool parse(const std::wstring& command, const std::wstring& parameters, DynamicsCommand& result)
	{
		if (command != L"Compressor" && command != L"Limiter")
			return false;

		std::wistringstream in(numeric_text::normalizeDecimalComma(parameters));
		in.imbue(std::locale::classic());
		auto unit = [&](const wchar_t* expected) {
			std::wstring suffix;
			return (in >> suffix) && text::toLower(suffix) == expected;
		};
		auto number = [&](double& value) {
			return (in >> value) && std::isfinite(value);
		};

		DynamicsCommand parsed;
		parsed.limiter = command == L"Limiter";
		if (parsed.limiter)
			parsed.releaseMs = 70;
		std::wstring key;
		if (!(in >> key) || key != (parsed.limiter ? L"Ceiling" : L"Threshold")
			|| !number(parsed.levelDb) || !unit(L"db"))
			return false;
		// Positive levels are valid before a later attenuation in the float chain.
		const double linear = std::pow(10.0, parsed.levelDb / 20.0);
		if (!std::isfinite(linear) || linear <= 0)
			return false;

		bool hasRatio = false;
		bool hasAttack = false;
		bool hasRelease = false;
		while (in >> key)
		{
			if (!parsed.limiter && key == L"Ratio" && !hasRatio)
			{
				if (!number(parsed.ratio) || parsed.ratio < 1)
					return false;
				hasRatio = true;
			}
			else if (!parsed.limiter && key == L"Attack" && !hasAttack)
			{
				if (!number(parsed.attackMs) || parsed.attackMs < 0 || !unit(L"ms"))
					return false;
				hasAttack = true;
			}
			else if (key == L"Release" && !hasRelease)
			{
				if (!number(parsed.releaseMs) || parsed.releaseMs < 0 || !unit(L"ms"))
					return false;
				hasRelease = true;
			}
			else
				return false;
		}
		result = parsed;
		return true;
	}

	std::wstring serialize() const
	{
		std::wostringstream out;
		out.imbue(std::locale::classic());
		out << std::setprecision(15) << (limiter ? L"Ceiling " : L"Threshold ") << levelDb << L" dB";
		if (!limiter)
			out << L" Ratio " << ratio << L" Attack " << attackMs << L" ms";
		out << L" Release " << releaseMs << L" ms";
		return out.str();
	}
};
