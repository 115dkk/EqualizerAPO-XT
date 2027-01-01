/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "filters/LinkwitzTransformFilterFactory.h"

#include "engine/IFilter.h"
#include "filters/FilterFactoryRegistry.h"
#include "filters/LinkwitzTransformCommand.h"
#include "filters/LinkwitzTransformFilter.h"

// cppcheck does not expand the variadic registration macro.
// cppcheck-suppress unknownMacro
REGISTER_FILTER_FACTORY(FilterFactoryPriority::LinkwitzTransform,
	LinkwitzTransformFilterFactory, L"LinkwitzTransform")

LineOutcome LinkwitzTransformFilterFactory::createFilter(const std::wstring&,
	std::wstring& command, std::wstring& parameters)
{
	if (command != L"LinkwitzTransform")
		return LineOutcome::notMine();

	LinkwitzTransformCommand parsed;
	std::wstring error;
	if (!LinkwitzTransformCommand::parse(command, parameters, parsed, &error))
		return LineOutcome::malformed(std::move(error));
	return LineOutcome::produced(singleFilter(makeFilter<LinkwitzTransformFilter>(parsed)));
}
