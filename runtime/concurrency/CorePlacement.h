/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "platform/windows/CpuTopology.h"

namespace eapo::rt
{
	class CorePlacement
	{
	public:
#ifdef _WIN32
		static void setEfficiencyOnly(bool enabled) noexcept;
		static bool efficiencyOnly() noexcept;
		static void applyToCurrentThread() noexcept;
		static unsigned workerCap(unsigned fallback) noexcept;
		// Changes every time the option is set; a host that binds threads itself
		// compares it to learn that applyToCurrentThread is about to rebind.
		static unsigned long long changeCount() noexcept;
#else
		static void setEfficiencyOnly(bool) noexcept {}
		static bool efficiencyOnly() noexcept { return false; }
		static void applyToCurrentThread() noexcept {}
		static unsigned workerCap(unsigned fallback) noexcept { return fallback; }
		static unsigned long long changeCount() noexcept { return 0; }
#endif

		struct TestHooks
		{
			using Setter = bool (*)(const unsigned long*, unsigned long) noexcept;
			// Install/reset only with all processing threads stopped. The topology
			// must outlive every thread that uses it. nullptr restores production.
			static void install(const platform::cpu::Topology* topology, Setter setter) noexcept;
		};
	};
}
