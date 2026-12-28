/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Answers the hook events Claude Code sends around a tool call, so that an AI
	learns about a configuration line that does not work before it plays
	(issue #642). The event and the answer are JSON:
	https://code.claude.com/docs/en/hooks

	- PreToolUse for Write and Edit: the text about to be saved is checked. The
	  engine applies config.txt and the files it includes the moment they are
	  saved, so a save that would add a line the engine does not follow is
	  refused there. For other files, and for warnings, the AI is told and the
	  save goes on. A change can break a line in another file, or bring one into
	  use that was broken all along, so the whole tree is compared.
	- PreToolUse for Bash and PowerShell: what a command writes cannot be read
	  off the command, so the configuration folder is remembered.
	- PostToolUse and PostToolUseFailure for the same command: the files that
	  changed meanwhile are checked and the AI is told. They are playing by
	  then, so there is nothing to refuse.

	Only problems the edit adds are reported. A configuration may be years old
	and hold lines like that for its own reasons.
*/

#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace eapo::configcheck
{
struct ReviewSetup
{
	// The folder the engine reads (the registry's ConfigPath). Empty when
	// Equalizer APO is not set up here; edits are then only commented on.
	std::wstring configFolder;
	// Where the state before a shell command is kept until it has run.
	std::wstring stateFolder;
	// See CheckRequest::deviceStrings.
	std::function<std::vector<std::wstring>()> deviceStrings;
};

// The text to print: one JSON object, or nothing when there is nothing to say.
// Throws std::invalid_argument when eventText is not a hook event.
std::string answerHookEvent(std::string_view eventText, const ReviewSetup& setup);
}
