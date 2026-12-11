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
		virtual std::optional<unsigned> read(CoreClass target) noexcept = 0;
		virtual bool write(CoreClass target, unsigned percent) noexcept = 0;
	};

	IProcessorPowerPolicy& systemProcessorPowerPolicy() noexcept;
	// The marker binds a saved value to a scheme as well as a processor class.
	std::optional<std::wstring> activeProcessorPowerScheme() noexcept;
}
