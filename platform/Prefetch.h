/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifdef _WIN32
#include <immintrin.h>
#endif

namespace platform
{
inline void prefetch(const void* address) noexcept
{
#ifdef _WIN32
	_mm_prefetch(static_cast<const char*>(address), _MM_HINT_T0);
#else
	__builtin_prefetch(address, 0, 3);
#endif
}
}
