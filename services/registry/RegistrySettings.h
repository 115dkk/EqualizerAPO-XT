/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <optional>
#include <string>

class IRegistry;

namespace engineoptions
{
	enum class Option
	{
		IgnoreConvolutionSilence, ParallelConvolution, ManageProcessorMinimum, EfficiencyCoreProcessing,
		ReloadCrashedPlugins
	};

	// ignoreConvolutionSilenceValueName / parallelConvolutionValueName.
	const wchar_t* valueName(Option option) noexcept;
	// Exact, case-sensitive match on the value name; anything else is nullopt.
	std::optional<Option> optionNamed(const std::wstring& valueName) noexcept;

	// The state the engine reads (readIgnoreConvolutionSilence / readParallelConvolution).
	bool read(const IRegistry& registry, Option option) noexcept;
#ifdef _WIN32
	bool cpuOptionsDisabledForTests() noexcept;
#endif
}

// Defaults to enabled when the value is absent or cannot be read. Only the
// exact REG_SZ value L"false" disables trailing-silence removal.
bool readIgnoreConvolutionSilence(const IRegistry& registry) noexcept;

// Defaults to enabled; only the exact REG_SZ value L"false" disables it.
bool readParallelConvolution(const IRegistry& registry) noexcept;

// Defaults to enabled; only the exact REG_SZ value L"false" disables it.
bool readManageProcessorMinimum(const IRegistry& registry) noexcept;

// Defaults to disabled; only the exact REG_SZ value L"true" enables it.
bool readEfficiencyCoreProcessing(const IRegistry& registry) noexcept;

// Defaults to disabled; only the exact REG_SZ value L"true" enables it.
bool readReloadCrashedPlugins(const IRegistry& registry) noexcept;
