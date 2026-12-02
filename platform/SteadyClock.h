/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>

#ifdef _WIN32
#include "platform/PlatformTypes.h"
#else
#include <chrono>
#include <unistd.h>
#endif

namespace platform
{
inline std::int64_t steadyTicks() noexcept
{
#ifdef _WIN32
	LARGE_INTEGER value{};
	return QueryPerformanceCounter(&value) ? value.QuadPart : 0;
#else
	return std::chrono::duration_cast<std::chrono::nanoseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

inline std::int64_t steadyFrequency() noexcept
{
#ifdef _WIN32
	LARGE_INTEGER value{};
	return QueryPerformanceFrequency(&value) ? value.QuadPart : 0;
#else
	return 1000000000ll;
#endif
}

inline std::uint32_t processId() noexcept
{
#ifdef _WIN32
	return GetCurrentProcessId();
#else
	return static_cast<std::uint32_t>(getpid());
#endif
}
}
