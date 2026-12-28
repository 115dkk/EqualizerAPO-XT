/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/EffectFilterFactory.h"

#include "engine/FilterEngine.h"
#include "filters/EffectCommands.h"
#include "filters/FilterFactoryRegistry.h"
#include "filters/HarmonicsFilter.h"
#include "filters/StereoWidthFilter.h"
#include "filters/ToneEffectFilter.h"

// cppcheck does not expand the variadic registration macro.
// cppcheck-suppress unknownMacro
REGISTER_FILTER_FACTORY(FilterFactoryPriority::Effects, EffectFilterFactory,
	L"Contour", L"BassShape", L"TrebleLift", L"Harmonics", L"StereoWidth")

namespace
{
template<class Command, class Filter>
LineOutcome makeEffect(const std::wstring& key, const std::wstring& text, bool bypass = false)
{
	Command parsed;
	std::wstring error;
	if (!Command::parse(key, text, parsed, &error))
		return LineOutcome::malformed(std::move(error));
	if (parsed.changesNothing() || bypass)
		return LineOutcome::consumed();
	return LineOutcome::produced(singleFilter(makeFilter<Filter>(parsed)));
}
}

LineOutcome EffectFilterFactory::createFilter(const std::wstring&, std::wstring& command, std::wstring& parameters)
{
	if (command == L"Contour")
		return makeEffect<ContourCommand, ToneEffectFilter>(command, parameters);
	if (command == L"BassShape")
		return makeEffect<BassShapeCommand, ToneEffectFilter>(command, parameters);
	if (command == L"TrebleLift")
		return makeEffect<TrebleLiftCommand, ToneEffectFilter>(command, parameters);
	if (command == L"Harmonics")
		return makeEffect<HarmonicsCommand, HarmonicsFilter>(command, parameters, engine() && engine()->isAnalysisMode());
	if (command == L"StereoWidth")
		return makeEffect<StereoWidthCommand, StereoWidthFilter>(command, parameters);
	return LineOutcome::notMine();
}
