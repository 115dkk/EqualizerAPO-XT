/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>

#ifdef _WIN32
#include "platform/PlatformTypes.h"
namespace platform
{
using AtomicWord32 = LONG;
using AtomicWord64 = LONG64;
inline AtomicWord32 loadAcquire(const volatile AtomicWord32* value) noexcept { return ReadAcquire(value); }
inline AtomicWord64 loadAcquire(const volatile AtomicWord64* value) noexcept { return ReadAcquire64(value); }
inline void storeRelease(volatile AtomicWord32* value, AtomicWord32 next) noexcept { WriteRelease(value, next); }
inline void storeRelease(volatile AtomicWord64* value, AtomicWord64 next) noexcept { WriteRelease64(value, next); }
}
#else
namespace platform
{
using AtomicWord32 = std::int32_t;
using AtomicWord64 = std::int64_t;
inline AtomicWord32 loadAcquire(const volatile AtomicWord32* value) noexcept
{
	return __atomic_load_n(value, __ATOMIC_ACQUIRE);
}
inline AtomicWord64 loadAcquire(const volatile AtomicWord64* value) noexcept
{
	return __atomic_load_n(value, __ATOMIC_ACQUIRE);
}
inline void storeRelease(volatile AtomicWord32* value, AtomicWord32 next) noexcept
{
	__atomic_store_n(value, next, __ATOMIC_RELEASE);
}
inline void storeRelease(volatile AtomicWord64* value, AtomicWord64 next) noexcept
{
	__atomic_store_n(value, next, __ATOMIC_RELEASE);
}
}
#endif
