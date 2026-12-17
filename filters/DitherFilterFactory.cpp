/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "filters/DitherFilterFactory.h"

#include "engine/FilterEngine.h"
#include "filters/DitherFilter.h"
#include "filters/FilterFactoryRegistry.h"
#include "services/logging/Logging.h"

// cppcheck-suppress unknownMacro ; cppcheck does not expand this variadic self-registration macro, which MSVC does
REGISTER_FILTER_FACTORY(FilterFactoryPriority::Dither,
	DitherFilterFactory, L"Dither")

FilterVector DitherFilterFactory::startOfConfiguration()
{
	request_.reset();
	return {};
}

LineOutcome DitherFilterFactory::createFilter(const std::wstring& configPath,
	std::wstring& command, std::wstring& parameters)
{
	(void)configPath;
	if (command != L"Dither")
		return LineOutcome::notMine();
	DitherCommand parsed;
	std::wstring error;
	if (!DitherCommand::parse(command, parameters, parsed, error))
		return LineOutcome::malformed(std::move(error));
	request_ = parsed;
	return LineOutcome::consumed();
}

FilterVector DitherFilterFactory::endOfConfiguration()
{
	FilterEngine* const filterEngine = engine();
	if (!request_.has_value() || filterEngine == nullptr)
		return {};

	const DitherCommand& request = *request_;
	if (request.algorithm == DitherAlgorithm::Off)
	{
		TraceF(L"Dither: Off");
		return {};
	}
	if (filterEngine->isAnalysisMode())
	{
		TraceF(L"Dither: %s does nothing in analysis mode",
			ditherAlgorithmName(request.algorithm));
		return {};
	}

	const bool sharedModeRender = filterEngine->actsAsSharedModeEndpoint()
		&& !filterEngine->isCapture();
	const DitherDepthDecision decision = resolveDitherDepth(
		request.depth, filterEngine->getOutputPcmBits(), sharedModeRender);
	if (decision.depth == 0)
	{
		TraceF(L"Dither: %s does nothing because %s",
			ditherAlgorithmName(request.algorithm), decision.reason.c_str());
		return {};
	}

	if (filterEngine->isPreMix() || filterEngine->isCapture())
	{
		TraceF(L"Dither: %s at %u bits on %u channels, after every other filter; "
			L"Windows mixes or scales after this instance, but dither still applies",
			ditherAlgorithmName(request.algorithm), decision.depth,
			filterEngine->getOutputChannelCount());
	}
	else
	{
		TraceF(L"Dither: %s at %u bits on %u channels, after every other filter",
			ditherAlgorithmName(request.algorithm), decision.depth,
			filterEngine->getOutputChannelCount());
	}
	return singleFilter(makeFilter<DitherFilter>(request.algorithm,
		decision.depth, filterEngine->getOutputChannelCount()));
}
