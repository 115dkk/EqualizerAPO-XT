/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/ConfigReaders.h"

#include "engine/FilterEngine.h"
#include "filters/SpatialObjectsFilter.h"

LineOutcome config::readSpatialObjects(ChannelLine& line)
{
	if (line.command != L"SpatialObjects")
		return LineOutcome::notMine();
	SpatialObjectsCommand parsed;
	std::wstring error;
	if (!SpatialObjectsCommand::parse(line.command, line.parameters, parsed, error))
		return LineOutcome::malformed(std::move(error));
	if (line.engine)
		line.engine->requestObjectFeed();
	return LineOutcome::produced(singleFilter(makeFilter<SpatialObjectsFilter>(line.engine, std::move(parsed))));
}
