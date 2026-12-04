/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "VSTPluginFilterFactory.h"

#include "FilterFactoryRegistry.h"
#include "VSTPluginCommand.h"
#include "services/logging/Logging.h"
#ifdef EAPO_VST_WINE_HOST
#include <cstdlib>
#include <fstream>
#include "text/WideString.h"
#include "WineHostVstFilter.h"
#endif
#ifdef EAPO_VST_ISOLATED
#include "IsolatedVstFilter.h"
#endif

REGISTER_FILTER_FACTORY(FilterFactoryPriority::VSTPlugin, VSTPluginFilterFactory, L"VSTPlugin")

#ifndef EAPO_VST_ISOLATED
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
#endif

LineOutcome VSTPluginFilterFactory::createFilter(const std::wstring&, std::wstring& command,
	std::wstring& parameters)
{
	if (command != L"VSTPlugin") return LineOutcome::notMine();
	const VSTPluginCommand parsed = VSTPluginCommand::parse(parameters);
	if (!parsed.valid) return LineOutcome::malformed(parsed.error);
	if (parsed.libraryPath.empty())
		return LineOutcome::malformed(L"expected Library followed by the path of a plugin");
#ifdef EAPO_VST_WINE_HOST
	const char* native = std::getenv("EAPO_XT_WINE_HOST_NATIVE");
	const char* payload = std::getenv("EAPO_XT_WINE_HOST_PAYLOAD");
	if (native != nullptr && *native != '\0' && payload != nullptr && *payload != '\0')
	{
		std::ifstream library(text::toUtf8(parsed.libraryPath), std::ios::binary);
		char signature[2]{};
		if (library.read(signature, sizeof(signature)) && signature[0] == 'M' && signature[1] == 'Z')
			return LineOutcome::produced(singleFilter(makeFilter<WineHostVstFilter>(parsed)));
	}
#endif
#ifdef EAPO_VST_ISOLATED
	return LineOutcome::produced(singleFilter(makeFilter<IsolatedVstFilter>(parsed)));
#else
	LogFStatic(L"VST plug-in host is not available in this Android build: %ls",
		parsed.libraryPath.c_str());
	return LineOutcome::produced(singleFilter(makeFilter<UnavailableVstPassThrough>()));
#endif
}
