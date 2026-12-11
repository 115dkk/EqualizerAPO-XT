/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The Editor runs unelevated, while the engine options live in an
	administrators-only registry key. The engine reloads when any value
	changes, so the Editor relaunches itself elevated with kSetArgument for one
	write. One UAC prompt per change was the maintainer's choice.
*/

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "services/windows/AudioEngineRestart.h"

class IRegistry;

namespace engineoptions
{
	enum class Option { IgnoreConvolutionSilence, ParallelConvolution, ManageProcessorMinimum, EfficiencyCoreProcessing };

	inline constexpr wchar_t kSetArgument[] = L"--eapo-set-engine-option";

	// ignoreConvolutionSilenceValueName / parallelConvolutionValueName.
	const wchar_t* valueName(Option option) noexcept;
	// Exact, case-sensitive match on the value name; anything else is nullopt.
	std::optional<Option> optionNamed(const std::wstring& valueName) noexcept;

	// The state the engine reads (readIgnoreConvolutionSilence / readParallelConvolution).
	bool read(const IRegistry& registry, Option option) noexcept;
	// Writes REG_SZ L"true" or L"false" under APP_REGPATH. Throws what IRegistry::writeValue throws.
	void write(IRegistry& registry, Option option, bool enabled);

	// kSetArgument, the value name and L"true"/L"false", joined with
	// winutil::joinCommandLineArguments.
	std::wstring setArguments(Option option, bool enabled);

	// The elevated child. `arguments` are the process arguments after the
	// program name. Exactly two arguments must follow the first kSetArgument:
	// a value name optionNamed accepts and L"true" or L"false" (exact case),
	// and nothing may follow them. Returns 0 after writing, 2 for any other
	// shape without writing anything, 1 when write throws (reportError gets
	// the message; a throwing reportError must not escape).
	int applySetArguments(IRegistry& registry, const std::vector<std::wstring>& arguments,
		const std::function<void(const std::wstring&)>& reportError) noexcept;

	enum class SetRequest { Applied, Declined, Failed };
	// Same contract as audioengine::requestRestart: launch failure with
	// ERROR_CANCELLED is Declined, any other launch failure, a missing process
	// handle, a timeout or a nonzero exit is Failed, exit 0 is Applied. Never
	// waits on a launch that did not start. Never throws.
	SetRequest requestSet(const std::wstring& exePath, Option option, bool enabled,
		const audioengine::ElevatedRun& run, const audioengine::WaitForExit& wait,
		unsigned long timeoutMs = 60000) noexcept;
	SetRequest requestSet(const std::wstring& exePath, Option option, bool enabled,
		const audioengine::ElevatedRun& run, unsigned long timeoutMs = 60000) noexcept;
}
