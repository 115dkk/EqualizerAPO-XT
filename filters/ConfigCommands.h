/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <set>
#include <span>
#include <string>

#include "engine/ConfigCommand.h"

namespace config
{
	std::span<const ConfigCommand> configCommands();
	const std::set<std::wstring>& knownConfigCommands();

	// The key is the text before the first colon. The engine, Editor cards and
	// ConfigCheck must agree on which keys are commands and which are prose.
	// Matching is case-sensitive: Equalizer APO 1.4.2 leaves "copy: a note to
	// self" inert. Accepting it as "Copy" would start routing audio.
	std::wstring canonicalCommand(const std::wstring& key);
}
