/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Checks configuration text for a writer who cannot hear the result: an AI
	(issue #642). It answers one question for every line: will the engine do
	what this line says?

	The engine answers most of it. checkConfiguration() runs a check load
	(EngineSetup::check), so the grammar here is the engine's and not a second
	one. On top of that the checker compares what a line says with what the
	engine read from it (ReadBack.h), because the parsers are forgiving on
	purpose and pass over a good deal without a word.

	It changes nothing: no file is written, no plug-in is loaded, no sound is
	touched.
*/

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace eapo::configcheck
{
enum class Severity
{
	// The engine does not do what the line says.
	Error,
	// The line does what it says, but probably not what was meant, or it
	// depends on something this check cannot see.
	Warning,
};

struct Finding
{
	Severity severity = Severity::Error;
	std::wstring file;
	// 1-based; 0 for a finding about the whole file.
	int line = 0;
	// The line as written, trimmed. Empty for the whole file.
	std::wstring source;
	// One or two plain English sentences: what happens, and what to write
	// instead when that is known.
	std::wstring message;

	bool operator==(const Finding&) const = default;
};

// Which files' findings a report holds.
enum class Extent
{
	File,
	// Also the files that file includes.
	WithIncludes,
	// Also the files that lead to it. A change to one file can break a line in
	// another: a channel its parent copies is gone, or a file that was never in
	// use has just been included.
	Tree,
};

struct CheckRequest
{
	// Absolute path of the file to check. It need not exist when content is set.
	std::wstring file;
	// The bytes about to be saved there. Without them the file is read.
	std::optional<std::string> content;
	// The configuration the engine loads (config.txt). When it includes file,
	// directly or not, file is checked in its place in that tree, with the
	// channels and variables the lines before it made. Empty: file stands alone.
	std::wstring root;
	Extent extent = Extent::File;
	// The device strings Device: patterns are compared with on this computer.
	// Called at most once, and only when a Device: line needs it. Empty
	// function: Device: patterns are not compared.
	std::function<std::vector<std::wstring>()> deviceStrings;
};

struct CheckReport
{
	// In file order, then line order, then errors before warnings.
	std::vector<Finding> findings;
	// Whether the text reads as a configuration at all: some of its lines are
	// commands, and they are not a stray few in a page of prose.
	bool looksLikeConfiguration = false;
	// file is root or is included below it, so the engine uses what is saved
	// there at once.
	bool playing = false;
	// Set when file could not be checked: it cannot be read, or its files include
	// each other too often to follow. findings is then empty.
	std::wstring readProblem;

	bool hasErrors() const;
};

CheckReport checkConfiguration(const CheckRequest& request);

// CheckReport::looksLikeConfiguration for bytes alone, without loading them.
bool looksLikeConfiguration(const std::string& bytes);

// The findings of after that before did not have, in after's order. Lines move
// when text above them changes, so a finding is recognized by its file, its
// line's text and its message; two equal ones count as two.
std::vector<Finding> newFindings(const std::vector<Finding>& before, const std::vector<Finding>& after);

// "config.txt:12: error: <message>\n    <source>" for each finding, the same
// form for people and for an AI. File names are given without their folder, and
// a finding about the whole file has no line number.
std::wstring describe(const std::vector<Finding>& findings);
}
