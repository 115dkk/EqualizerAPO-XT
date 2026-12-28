/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Reads a line the engine accepted back into text and looks for the words of
	the line that are missing from it.

	The command parsers skip what they do not understand, so that exports from
	other programs and old configurations load. "Copy: L=0.5*L + 0.5*R" loses
	everything after the first blank that way and says nothing. Reading back
	catches this for every command with one rule, without a second grammar:
	the parse is the engine's (filters/*Command.h), and so is the text it is
	turned back into where the command has a serialize().
*/

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace eapo::configcheck
{
struct ReadBack
{
	// The line as the engine understood it, in canonical spelling, such as
	// "Copy: L=0.5*L".
	std::wstring reading;
	// The words of the line that are not in the reading, in their order.
	std::vector<std::wstring> lost;
	// Further things the parser said it left out, each a full sentence.
	std::vector<std::wstring> notes;
};

struct ReadBackContext
{
	// The file writes numbers with a decimal comma somewhere, so a point in
	// front of three digits separates thousands ("Fc 8.000 Hz" is 8000 Hz).
	bool decimalComma = false;
};

// command is the line's trimmed key, parameters the text after the colon with
// expressions replaced (ConfigLineFacts). Empty when the command has no
// reading (see readsBack) or its parser rejects the line.
std::optional<ReadBack> readBack(const std::wstring& command, const std::wstring& parameters,
	const ReadBackContext& context = {});

// How each registered command is covered. The suite walks the engine's command
// list and fails for one that is missing here, so a new filter has to decide.
enum class ReadBackCoverage
{
	Missing,
	// readBack() compares its words.
	Compared,
	// Its parser rejects whatever it does not understand, or there is nothing
	// to compare (EndIf). The table entry says why.
	NotNeeded,
};
ReadBackCoverage readBackCoverage(const std::wstring& canonicalCommand);
}
