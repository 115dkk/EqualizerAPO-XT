/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "VSTPluginFilterFactory.h"

#include "FilterFactoryRegistry.h"
#include "VSTPluginCommand.h"
#include "services/logging/Logging.h"
#if defined(EAPO_VST_WINE_HOST) || defined(EAPO_VST_ISOLATED)
#include "text/WideString.h"
#include "vst/isolated/PluginFile.h"
#endif
#ifdef EAPO_VST_WINE_HOST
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
#if defined(EAPO_VST_WINE_HOST) || defined(EAPO_VST_ISOLATED)
	using namespace eapo::vst::isolated;
	const auto info = inspectPluginFile(text::toUtf8(parsed.libraryPath));
	if (info.problem == PluginFileProblem::WrongMachine)
		return LineOutcome::malformed(L"wrong machine for plugin");
	if (info.problem == PluginFileProblem::NotAModule)
		return LineOutcome::malformed(L"not a module");
	if (info.problem == PluginFileProblem::NotAPlugin)
		return LineOutcome::malformed(L"not a VST plugin");
#ifdef EAPO_VST_WINE_HOST
	if (info.problem == PluginFileProblem::None && info.runtime == PluginRuntime::Windows)
		return LineOutcome::produced(singleFilter(makeFilter<WineHostVstFilter>(parsed)));
#endif
#endif
#ifdef EAPO_VST_ISOLATED
	return LineOutcome::produced(singleFilter(makeFilter<IsolatedVstFilter>(parsed)));
#else
	LogFStatic(L"VST plug-in host is not available in this Android build: %ls",
		parsed.libraryPath.c_str());
	return LineOutcome::produced(singleFilter(makeFilter<UnavailableVstPassThrough>()));
#endif
}
