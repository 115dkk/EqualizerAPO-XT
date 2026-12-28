/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Writes the Claude Code plug-in folder for this installation.

	The marketplace entry in .claude-plugin/marketplace.json names no files. It
	runs the installed ConfigCheck.exe, which writes the plug-in and prints where
	(a "command" source: https://code.claude.com/docs/en/plugins/marketplace-reference).
	The syntax an AI reads, the check and the engine therefore always come from
	the same build (docs/adr/0005).
*/

#pragma once

#include <string>

namespace eapo::configcheck
{
// Brings targetFolder in line with templateFolder: every file is written there,
// files an earlier version wrote and this one does not have are removed, and a
// file that is already right is left alone. Files this program did not write
// are never touched. Two markers are replaced on the way:
//   @CONFIG_CHECK@  the path of program (escaped for JSON in .json files)
//   @VERSION@       the version of this build
// The template's plugin.json goes to .claude-plugin\plugin.json.
// Throws std::runtime_error naming the file that could not be read or written.
void writeClaudePlugin(const std::wstring& templateFolder, const std::wstring& targetFolder,
	const std::wstring& program);
}
