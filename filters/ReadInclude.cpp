/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"

#include "services/logging/Logging.h"
#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "IncludeCommand.h"
#include "services/security/ConfigFileReference.h"

using std::vector;
using std::wstring;

const int RECURSION_LIMIT = 100;

LineOutcome config::readInclude(ConfigLine& line)
{
	auto& [engine, configPath, command, parameters] = line;
	IncludeCommand cmd;
	if (!IncludeCommand::parse(command, parameters, cmd))
		return LineOutcome::notMine();

	// Counted before the file is looked at: opening it takes the most time.
	if (!engine.mayFollowInclude())
		return LineOutcome::consumed();

	// Read by the rule every file a line names shares (audit #348 A1):
	// relative to the including config file, quotes and %VARIABLES% taken
	// the way Convolution always took them.
	ConfigFileReference::Target file = engine.judgeIncludedFile(configPath, cmd.path);
	// Only missing, and about to be saved: a check load has its text.
	const bool aboutToExist = !file && file.refusal.empty() && engine.isReplacedForCheck(file.path.path());
	if (!file && !aboutToExist)
		return LineOutcome::malformed(file.problem(L"configuration file"));
	if (engine.isBeingChecked(file.path.path()))
	{
		// A file may include itself as a loop that an If ends. A check load keeps
		// every If open, so the loop would never end, and its lines are being
		// read already.
		if (engine.isBelowIf())
			return LineOutcome::consumed();
		return LineOutcome::malformed(L"this file is already being read here, so it would repeat itself "
			+ std::to_wstring(RECURSION_LIMIT) + L" times");
	}
	if (engine.includeDepth() >= RECURSION_LIMIT)
		return LineOutcome::malformed(L"not included: includes are nested more than " + std::to_wstring(RECURSION_LIMIT) + L" deep");

	if (aboutToExist)
		engine.loadReplacementForCheck();
	else
		engine.loadConfigFile(std::move(file.path));
	return LineOutcome::consumed();
}
