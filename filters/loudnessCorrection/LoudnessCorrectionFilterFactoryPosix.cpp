/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/loudnessCorrection/LoudnessCorrectionFilterFactory.h"

#include "filters/FilterFactoryRegistry.h"
#include "filters/loudnessCorrection/LoudnessCorrectionCommand.h"
#include "services/logging/Logging.h"

REGISTER_FILTER_FACTORY(FilterFactoryPriority::LoudnessCorrection,
	LoudnessCorrectionFilterFactory, L"LoudnessCorrection")

namespace
{
class AndroidLoudnessPassThrough final : public IFilter
{
public:
	std::vector<std::wstring> initialize(float, unsigned,
		std::vector<std::wstring> channels) override { return channels; }
	void process(double**, double**, unsigned) override {}
	bool producesTailFromSilentInput() const override { return false; }
};
}

LoudnessCorrectionFilterFactory::LoudnessCorrectionFilterFactory() = default;

LineOutcome LoudnessCorrectionFilterFactory::createFilter(const std::wstring&,
	std::wstring& command, std::wstring& parameters)
{
	LoudnessCorrectionCommand parsed;
	if (!LoudnessCorrectionCommand::parse(command, parameters, parsed))
	{
		if (command != L"LoudnessCorrection") return LineOutcome::notMine();
		return LineOutcome::malformed(L"expected State, ReferenceLevel and ReferenceOffset, as in "
			L"\"State 1 ReferenceLevel 75 ReferenceOffset 0\"");
	}
	LogFStatic(L"Loudness correction endpoint-volume tracking is not available in this Android build");
	return LineOutcome::produced(singleFilter(makeFilter<AndroidLoudnessPassThrough>()));
}
