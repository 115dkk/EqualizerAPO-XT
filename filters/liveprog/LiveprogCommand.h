/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <utility>
#include <vector>

// Grammar owner of the "Liveprog:" config line, shared by the engine factory
// and the Editor GUI.
//
// A Liveprog line runs an EEL script (the "liveprog" script family, see
// LiveprogScript) as a filter: the script's @sample section is executed once
// per frame with the channel samples in the spl0..splN variables. The line
// names the script and optionally assigns values to the parameters the script
// declares in its header:
//
//   Liveprog: scripts/bass.eel gain=-4 freq=80
//
// The script path follows the same reference rules as an impulse response
// (relative to the configuration file, quotes when it contains spaces), and
// the parameters carry decimal numbers in the config-line spelling.
struct LiveprogCommand
{
	// The script reference as written (quotes and surrounding whitespace
	// gone); the factory resolves it like any other file reference.
	std::wstring scriptPath;
	// Assignments from the line, in written order. A key given twice is a
	// malformed line, so the keys are unique.
	std::vector<std::pair<std::wstring, double>> parameterValues;

	std::wstring serialize() const;
	// The command word must be "Liveprog" (case-sensitive like every other
	// command). Returns false and fills *error when the path is empty or a
	// parameter text is not a key=value pair with a finite number.
	static bool parse(const std::wstring& command, const std::wstring& parameters,
		LiveprogCommand& out, std::wstring* error = nullptr);
};
