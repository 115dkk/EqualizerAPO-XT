/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/SpatialObjectsFilterFactory.h"

#include "engine/FilterEngine.h"
#include "filters/FilterFactoryRegistry.h"
#include "filters/SpatialObjectsFilter.h"

// cppcheck-suppress unknownMacro ; cppcheck does not expand this variadic self-registration macro, which MSVC does
REGISTER_FILTER_FACTORY(FilterFactoryPriority::SpatialObjects, SpatialObjectsFilterFactory, L"SpatialObjects")

LineOutcome SpatialObjectsFilterFactory::createFilter(const std::wstring&, std::wstring& command,
	std::wstring& parameters)
{
	if (command != L"SpatialObjects")
		return LineOutcome::notMine();
	SpatialObjectsCommand parsed;
	std::wstring error;
	if (!SpatialObjectsCommand::parse(command, parameters, parsed, error))
		return LineOutcome::malformed(std::move(error));
	if (engine())
		engine()->requestObjectFeed();
	return LineOutcome::produced(singleFilter(makeFilter<SpatialObjectsFilter>(engine(), std::move(parsed))));
}
