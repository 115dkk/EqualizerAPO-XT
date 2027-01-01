/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <vector>

// A parameter declared by an EEL (Liveprog) script header, e.g.
//   gain:-8<-30,15,0.5>Volume gain (dB)
//   curve:3<0,2,1>{flat,pink,brown}Noise colour
struct LiveprogParameter
{
	std::wstring key;
	std::wstring description;
	double defaultValue = 0.0;
	// The value the script body currently assigns, which the config line may
	// override; applyParameters writes it back into the code.
	double value = 0.0;
	double minimum = 0.0;
	double maximum = 0.0;
	double step = 0.1;
	// List parameters pick one of listOptions by integer index.
	bool isList = false;
	std::vector<std::wstring> listOptions;

	bool hasDefault() const;
};

// The parsed metadata of an EEL (Liveprog) script: the header the Editor
// shows and edits, and the section split the filter compiles.
struct LiveprogScriptInfo
{
	std::wstring path;
	std::wstring name;        // file name without extension
	std::wstring description; // the "desc:" line
	std::vector<std::wstring> tags;
	std::vector<LiveprogParameter> parameters;
	std::wstring code;        // the full script text
	bool hasInitSection = false;
	bool hasSampleSection = false;
};

// Parser for the EEL (Liveprog) script header, shared between the engine
// filter and the Editor GUI. The caller reads the script bytes (the engine
// through the judged file reference, the Editor through QFile) and hands
// them over as UTF-8.
class LiveprogScript
{
public:
	// Fills `info` from the script text (UTF-8 bytes as read from disk).
	// Returns false when the script has no @sample section, the one thing a
	// script needs to run as a filter.
	static bool parse(const std::wstring& path, const std::string& utf8Bytes, LiveprogScriptInfo& info);

	// Splits the script into its @init and @sample section bodies. Either
	// side may come out empty; the sections may stand in either order.
	static void sections(const std::wstring& code, std::wstring& initCode, std::wstring& sampleCode);
};
