/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <algorithm>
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

	static bool parse(const std::wstring& command, std::wstring parameters, DynamicsCommand& result)
	{
		if (command != L"Compressor" && command != L"Limiter")
			return false;

		std::replace(parameters.begin(), parameters.end(), L',', L'.');
		std::wistringstream in(parameters);
		in.imbue(std::locale::classic());
		auto token = [&](const wchar_t* expected) {
			std::wstring word;
			return (in >> word) && word == expected;
		};
		auto number = [&](double& value, double low, double high) {
			return (in >> value) && std::isfinite(value) && value >= low && value <= high;
		};

		DynamicsCommand parsed;
		parsed.limiter = command == L"Limiter";
		if (!token(parsed.limiter ? L"Ceiling" : L"Threshold")
			|| !number(parsed.levelDb, -96, 0) || !token(L"dB"))
			return false;
		if (!parsed.limiter && (!token(L"Ratio") || !number(parsed.ratio, 1, 100)
			|| !token(L"Attack") || !number(parsed.attackMs, 0, 1000) || !token(L"ms")))
			return false;
		if (!token(L"Release") || !number(parsed.releaseMs, 1, 5000) || !token(L"ms"))
			return false;
		in >> std::ws;
		if (!in.eof())
			return false;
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
