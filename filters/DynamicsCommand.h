/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>

// The Compressor and Limiter commands. A line is named settings in any order,
// each once: "Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms" or
// "Ceiling -3 dB Release 70 ms". The level has to be there; what else is left
// out has its default. Names and units match in any case, and a number may go
// without its unit.
struct DynamicsCommand
{
	bool limiter = false;
	// The compressor's Threshold or the limiter's Ceiling. Above 0 dB is fine:
	// a later line can turn the sound down.
	double levelDb = -16;
	double ratio = 3;
	double attackMs = 3;
	double releaseMs = 120;

	// What the picker inserts.
	static DynamicsCommand defaults(bool limiter);

	// Answers a foreign command with false and an empty error. A refused line
	// leaves result as it was.
	static bool parse(const std::wstring& command, const std::wstring& parameters,
		DynamicsCommand& result, std::wstring* error = nullptr);
	std::wstring serialize() const;
};
