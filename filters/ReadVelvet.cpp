/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "filters/ConfigReaders.h"

#include "engine/FilterEngine.h"
#include "VelvetCommand.h"
#include "VelvetFilter.h"

LineOutcome config::readVelvet(ConfigLine& line)
{
	VelvetCommand parsed;
	std::wstring error;
	if (!VelvetCommand::parse(line.command, line.parameters, parsed, &error))
	{
		if (error.empty())
			return LineOutcome::notMine();
		return LineOutcome::malformed(error);
	}

	if (line.engine.isAnalysisMode() && parsed.parameters.dynamic)
	{
		parsed.parameters.dynamic = false;
		line.engine.markFrozenDynamicAnalysis();
	}
	return LineOutcome::produced(singleFilter(makeFilter<VelvetFilter>(parsed.parameters)));
}
