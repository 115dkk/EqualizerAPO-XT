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
		{Option::EfficiencyCoreProcessing, efficiencyCoreProcessingValueName, false}
	};

	consteval OptionSetting lookup(Option option)
	{
		for (const auto& setting : settings)
			if (setting.option == option)
				return setting;
		throw "missing engine option";
	}

	OptionSetting settingFor(Option option) noexcept
	{
		switch (option)
		{
		case Option::IgnoreConvolutionSilence:
			return lookup(Option::IgnoreConvolutionSilence);
		case Option::ParallelConvolution:
			return lookup(Option::ParallelConvolution);
		case Option::ManageProcessorMinimum:
			return lookup(Option::ManageProcessorMinimum);
		case Option::EfficiencyCoreProcessing:
			return lookup(Option::EfficiencyCoreProcessing);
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
