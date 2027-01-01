/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "filters/ConfigReaders.h"

#include "engine/FilterEngine.h"
#include "filters/DitherFilter.h"
#include "services/logging/Logging.h"

LineOutcome config::readDither(ConfigLine& line)
{
	if (line.command != L"Dither")
		return LineOutcome::notMine();
	DitherCommand parsed;
	std::wstring error;
	if (!DitherCommand::parse(line.command, line.parameters, parsed, error))
		return LineOutcome::malformed(std::move(error));
	line.engine.requestDither(parsed);
	return LineOutcome::consumed();
}

FilterVector config::finishDither(const FilterEngine& engine, const DitherCommand& request)
{
	if (request.algorithm == DitherAlgorithm::Off)
	{
		Logging::log(__FILE__, __LINE__, &engine, true, L"Dither: Off");
		return {};
	}
	if (engine.isAnalysisMode())
	{
		Logging::log(__FILE__, __LINE__, &engine, true, L"Dither: %s does nothing in analysis mode",
			ditherAlgorithmName(request.algorithm));
		return {};
	}

	const bool sharedModeRender = engine.actsAsSharedModeEndpoint() && !engine.isCapture();
	const DitherDepthDecision decision = resolveDitherDepth(
		request.depth, engine.getOutputPcmBits(), sharedModeRender);
	if (decision.depth == 0)
	{
		Logging::log(__FILE__, __LINE__, &engine, true, L"Dither: %s does nothing because %s",
			ditherAlgorithmName(request.algorithm), decision.reason.c_str());
		return {};
	}

	if (engine.isPreMix() || engine.isCapture())
	{
		Logging::log(__FILE__, __LINE__, &engine, true, L"Dither: %s at %u bits on %u channels, after every other filter; "
			L"Windows mixes or scales after this instance, but dither still applies",
			ditherAlgorithmName(request.algorithm), decision.depth,
			engine.getOutputChannelCount());
	}
	else
	{
		Logging::log(__FILE__, __LINE__, &engine, true, L"Dither: %s at %u bits on %u channels, after every other filter",
			ditherAlgorithmName(request.algorithm), decision.depth,
			engine.getOutputChannelCount());
	}
	return singleFilter(makeFilter<DitherFilter>(request.algorithm,
		decision.depth, engine.getOutputChannelCount()));
}
