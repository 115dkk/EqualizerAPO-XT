/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "services/windows/EngineOptionChange.h"

#include <algorithm>

#include "platform/windows/CommandLineQuoting.h"
#include "services/registry/IRegistry.h"
#include "services/registry/RegistryError.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistrySettings.h"

namespace engineoptions
{
	const wchar_t* valueName(Option option) noexcept
	{
		switch (option)
		{
		case Option::IgnoreConvolutionSilence:
			return ignoreConvolutionSilenceValueName;
		case Option::ParallelConvolution:
			return parallelConvolutionValueName;
		case Option::ManageProcessorMinimum:
			return manageProcessorMinimumValueName;
		case Option::EfficiencyCoreProcessing:
			return efficiencyCoreProcessingValueName;
		}
		return L"";
	}

	std::optional<Option> optionNamed(const std::wstring& name) noexcept
	{
		if (name == ignoreConvolutionSilenceValueName)
			return Option::IgnoreConvolutionSilence;
		if (name == parallelConvolutionValueName)
			return Option::ParallelConvolution;
		if (name == manageProcessorMinimumValueName)
			return Option::ManageProcessorMinimum;
		if (name == efficiencyCoreProcessingValueName)
			return Option::EfficiencyCoreProcessing;
		return std::nullopt;
	}

	bool read(const IRegistry& registry, Option option) noexcept
	{
		switch (option)
		{
		case Option::IgnoreConvolutionSilence:
			return readIgnoreConvolutionSilence(registry);
		case Option::ParallelConvolution:
			return readParallelConvolution(registry);
		case Option::ManageProcessorMinimum:
			return readManageProcessorMinimum(registry);
		case Option::EfficiencyCoreProcessing:
			return readEfficiencyCoreProcessing(registry);
		}
		return true;
	}

	void write(IRegistry& registry, Option option, bool enabled)
	{
		registry.writeValue(APP_REGPATH, valueName(option), enabled ? L"true" : L"false");
	}

	std::wstring setArguments(Option option, bool enabled)
	{
		return winutil::joinCommandLineArguments(
			{kSetArgument, valueName(option), enabled ? L"true" : L"false"});
	}

	int applySetArguments(IRegistry& registry, const std::vector<std::wstring>& arguments,
		const std::function<void(const std::wstring&)>& reportError) noexcept
	{
		// Without kSetArgument the index is the size, which fails the same test.
		const size_t setIndex = static_cast<size_t>(
			std::find(arguments.begin(), arguments.end(), kSetArgument) - arguments.begin());
		if (setIndex + 3 != arguments.size())
			return 2;

		const std::optional<Option> option = optionNamed(arguments[setIndex + 1]);
		const std::wstring& state = arguments[setIndex + 2];
		if (!option || (state != L"true" && state != L"false"))
			return 2;

		try
		{
			write(registry, *option, state == L"true");
			return 0;
		}
		catch (const RegistryError& error)
		{
			try
			{
				reportError(error.getMessage());
			}
			catch (...)
			{
			}
		}
		catch (...)
		{
			try
			{
				reportError(L"Writing the engine option failed");
			}
			catch (...)
			{
			}
		}
		return 1;
	}

	SetRequest requestSet(const std::wstring& exePath, Option option, bool enabled,
		const audioengine::ElevatedRun& run, const audioengine::WaitForExit& wait,
		unsigned long timeoutMs) noexcept
	{
		try
		{
			auto launch = run(exePath, setArguments(option, enabled));
			if (!launch.started)
				return launch.error == ERROR_CANCELLED ? SetRequest::Declined : SetRequest::Failed;
			if (!launch.process)
				return SetRequest::Failed;
			const auto exitCode = wait(launch.process.get(), timeoutMs);
			return exitCode && *exitCode == 0 ? SetRequest::Applied : SetRequest::Failed;
		}
		catch (...)
		{
			return SetRequest::Failed;
		}
	}

	SetRequest requestSet(const std::wstring& exePath, Option option, bool enabled,
		const audioengine::ElevatedRun& run, unsigned long timeoutMs) noexcept
	{
		return requestSet(exePath, option, enabled, run, audioengine::waitForProcessExit, timeoutMs);
	}
}
