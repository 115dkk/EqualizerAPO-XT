/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/VSTPluginFilterFactory.h"

#include "filters/FilterFactoryRegistry.h"
#include "filters/VSTPluginCommand.h"
#include "services/logging/Logging.h"

REGISTER_FILTER_FACTORY(FilterFactoryPriority::VSTPlugin, VSTPluginFilterFactory, L"VSTPlugin")

namespace
{
class UnavailableVstPassThrough final : public IFilter
{
public:
	std::vector<std::wstring> initialize(float, unsigned,
		std::vector<std::wstring> channelNames) override
	{
		return channelNames;
	}
	void process(double**, double**, unsigned) override {}
	bool producesTailFromSilentInput() const override { return false; }
};
}

LineOutcome VSTPluginFilterFactory::createFilter(const std::wstring&, std::wstring& command,
	std::wstring& parameters)
{
	if (command != L"VSTPlugin") return LineOutcome::notMine();
	const VSTPluginCommand parsed = VSTPluginCommand::parse(parameters);
	if (!parsed.valid) return LineOutcome::malformed(parsed.error);
	if (parsed.libraryPath.empty())
		return LineOutcome::malformed(L"expected Library followed by the path of a plugin");
	LogFStatic(L"VST plug-in host is not available in this Android build: %ls",
		parsed.libraryPath.c_str());
	return LineOutcome::produced(singleFilter(makeFilter<UnavailableVstPassThrough>()));
}
