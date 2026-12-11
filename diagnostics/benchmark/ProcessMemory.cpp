/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "diagnostics/benchmark/ProcessMemory.h"

#ifdef _WIN32
#include <psapi.h>
#include <windows.h>
#endif

namespace eapo::bench
{
unsigned long long processPrivateBytes()
{
#ifdef _WIN32
	PROCESS_MEMORY_COUNTERS_EX counters = {};
	counters.cb = sizeof(counters);
	if (!K32GetProcessMemoryInfo(GetCurrentProcess(),
		reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)))
	{
		return 0;
	}
	return static_cast<unsigned long long>(counters.PrivateUsage);
#else
	return 0;
#endif
}
}
