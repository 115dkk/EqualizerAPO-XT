/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "IRegistry.h"
#include "RegistryPaths.h"
#include "RegistrySettings.h"

namespace
{
	using engineoptions::Option;

	struct OptionSetting
	{
		Option option;
		const wchar_t* name;
		bool defaultValue;
	};

	constexpr OptionSetting settings[] = {
		{Option::IgnoreConvolutionSilence, ignoreConvolutionSilenceValueName, true},
		{Option::ParallelConvolution, parallelConvolutionValueName, true},
		// On unless the value says false, like the two convolution options: the
		// measured cost is a few watts while a heavy chain plays and nothing
		// otherwise (maintainer's decision, 2026-12-11).
		{Option::ManageProcessorMinimum, manageProcessorMinimumValueName, true},
		{Option::EfficiencyCoreProcessing, efficiencyCoreProcessingValueName, false},
		{Option::ReloadCrashedPlugins, reloadCrashedPluginsValueName, false}
	};

	consteval OptionSetting lookup(Option option)
	{
		for (const auto& setting : settings)
			if (setting.option == option)
				return setting;
		throw "missing engine option";
	}

	// One constant per option, evaluated at compile time: an option missing
	// from the table stops the build here, and settingFor below calls nothing
	// that could throw.
	constexpr OptionSetting ignoreConvolutionSilenceSetting = lookup(Option::IgnoreConvolutionSilence);
	constexpr OptionSetting parallelConvolutionSetting = lookup(Option::ParallelConvolution);
	constexpr OptionSetting manageProcessorMinimumSetting = lookup(Option::ManageProcessorMinimum);
	constexpr OptionSetting efficiencyCoreProcessingSetting = lookup(Option::EfficiencyCoreProcessing);
	constexpr OptionSetting reloadCrashedPluginsSetting = lookup(Option::ReloadCrashedPlugins);

	OptionSetting settingFor(Option option) noexcept
	{
		switch (option)
		{
		case Option::IgnoreConvolutionSilence:
			return ignoreConvolutionSilenceSetting;
		case Option::ParallelConvolution:
			return parallelConvolutionSetting;
		case Option::ManageProcessorMinimum:
			return manageProcessorMinimumSetting;
		case Option::EfficiencyCoreProcessing:
			return efficiencyCoreProcessingSetting;
		case Option::ReloadCrashedPlugins:
			return reloadCrashedPluginsSetting;
		}
		return {option, L"", true};
	}

	bool readOption(const IRegistry& registry, Option option) noexcept
	{
		const auto setting = settingFor(option);
		if (!*setting.name)
			return setting.defaultValue;
		try
		{
			const auto value = registry.readValue(APP_REGPATH, setting.name);
			return setting.defaultValue ? value != L"false" : value == L"true";
		}
		catch (...)
		{
			return setting.defaultValue;
		}
	}
}

const wchar_t* engineoptions::valueName(Option option) noexcept
{
	return settingFor(option).name;
}

std::optional<engineoptions::Option> engineoptions::optionNamed(const std::wstring& name) noexcept
{
	for (const auto& setting : settings)
		if (name == setting.name)
			return setting.option;
	return std::nullopt;
}

bool engineoptions::read(const IRegistry& registry, Option option) noexcept
{
	return readOption(registry, option);
}

#ifdef _WIN32
bool engineoptions::cpuOptionsDisabledForTests() noexcept
{
	wchar_t value[2] = {};
	const DWORD length = GetEnvironmentVariableW(L"EAPO_XT_TEST_NO_CPU_OPTIONS", value, 2);
	return length > 1 || (length == 1 && value[0] != L'0');
}
#endif

bool readParallelConvolution(const IRegistry& registry) noexcept
{
	return readOption(registry, Option::ParallelConvolution);
}

bool readIgnoreConvolutionSilence(const IRegistry& registry) noexcept
{
	return readOption(registry, Option::IgnoreConvolutionSilence);
}

bool readManageProcessorMinimum(const IRegistry& registry) noexcept
{
	return readOption(registry, Option::ManageProcessorMinimum);
}

bool readEfficiencyCoreProcessing(const IRegistry& registry) noexcept
{
	return readOption(registry, Option::EfficiencyCoreProcessing);
}

bool readReloadCrashedPlugins(const IRegistry& registry) noexcept
{
	return readOption(registry, Option::ReloadCrashedPlugins);
}
