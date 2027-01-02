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
#include "text/WideString.h"
#include <mpParser.h>
#include "services/logging/Logging.h"
#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "StageCommand.h"

using std::vector;
using std::wstring;

void config::defineStageConstant(FilterEngine& engine)
{
	engine.getParser()->defineConst(L"stage",
		engine.isCapture() ? L"capture" : engine.isPreMix() ? L"pre-mix" : L"post-mix");
}

LineOutcome config::readStage(ConfigLine& line)
{
	auto& [engine, file, command, parameters] = line;
	StageCommand cmd;
	if (StageCommand::parse(command, parameters, cmd))
	{
		// The rule itself is StageCommand's, shared with the Editor's channel
		// flow; this reader only reports the decision to the load session.
		wstring matchingPart;
		const bool stageMatches = cmd.matches(engine.isPreMix(), engine.isCapture(), &matchingPart);
		ConfigRefusal refusal = ConfigRefusal::Other;
		for (const wstring& part : cmd.stages)
		{
			if (!StageCommand::isKnownStage(part))
			{
				// Unknown parts are reported separately while known parts still
				// determine whether this stage applies.
				refusal = ConfigRefusal::UnknownStage;
				engine.reportParseError(command, L"unknown stage \"" + part
					+ L"\"; the stages are pre-mix, post-mix and capture", refusal);
			}
		}
		engine.setGate(ConfigGateKind::Stage, stageMatches);

		if (stageMatches)
			Logging::log(__FILE__, __LINE__, &engine, true, L"Matching stage \"%s\"", matchingPart.c_str());
		else
			// Log the author's text (trimmed, lower-cased) rather than the
			// canonical serialization, which would collapse repeated spaces.
			Logging::log(__FILE__, __LINE__, &engine, true, L"Not matching stage set \"%s\"", text::toLower(text::trim(parameters)).c_str());
		return LineOutcome::consumed(refusal);
	}

	return LineOutcome::notMine();
}
