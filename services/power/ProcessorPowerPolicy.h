/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <optional>
#include <string>

namespace eapo::power
{
	enum class CoreClass { Efficiency, Performance };

	constexpr CoreClass processorFloorTarget(bool hybrid, bool efficiencyOnly) noexcept
	{
		return hybrid && !efficiencyOnly ? CoreClass::Performance : CoreClass::Efficiency;
	}

	class IProcessorPowerPolicy
	{
	public:
		virtual ~IProcessorPowerPolicy() = default;
		virtual bool onMains() noexcept = 0;
		virtual std::optional<unsigned> read(const std::wstring& scheme, CoreClass target) noexcept = 0;
		virtual bool write(const std::wstring& scheme, CoreClass target, unsigned percent) noexcept = 0;
		// Whether this process may change the value at all: stores the value the
		// scheme already holds, which changes nothing. The audio service runs as
		// LOCAL SERVICE, and a policy that can be read is not thereby writable.
		virtual bool writable(const std::wstring& scheme, CoreClass target) noexcept = 0;
		// Whether the power scheme still exists. A read that fails does not say
		// so: only a scheme that is gone makes its recovery marker void.
		virtual bool schemeExists(const std::wstring& scheme) noexcept = 0;
	};

	IProcessorPowerPolicy& systemProcessorPowerPolicy() noexcept;
	// The marker binds a saved value to a scheme as well as a processor class.
	std::optional<std::wstring> activeProcessorPowerScheme() noexcept;
}
