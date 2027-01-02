/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "ConfigReaders.h"
#include "DynamicsCommand.h"
#include "DynamicsFilter.h"
#include "engine/FilterEngine.h"

LineOutcome config::readDynamics(ConfigLine& line)
{
	if (line.command != L"Compressor" && line.command != L"Limiter")
		return LineOutcome::notMine();
	DynamicsCommand config;
	std::wstring error;
	if (!DynamicsCommand::parse(line.command, line.parameters, config, &error))
		return LineOutcome::malformed(error);
	// The analysis sends one impulse through the configuration. Turned down by
	// these filters it would show every frequency lower than it is played.
	if (line.engine.isAnalysisMode())
		return LineOutcome::consumed();
	return LineOutcome::produced(singleFilter(makeFilter<DynamicsFilter>(config)));
}
