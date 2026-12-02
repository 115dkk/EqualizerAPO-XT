/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

// _mm_prefetch belongs to x86 and x64. MSVC's <immintrin.h> is an #error on
// ARM64, so the header is included for those two targets only.
#if defined(_MSC_VER) && !defined(__clang__) && (defined(_M_X64) || defined(_M_IX86))
#define EAPO_PREFETCH_X86_INTRINSIC 1
#include <immintrin.h>
#endif

namespace platform
{
// A hint to the processor. A target this header knows no prefetch for does
// nothing, which is what the Windows ARM64 build has always done.
inline void prefetch(const void* address) noexcept
{
#if defined(EAPO_PREFETCH_X86_INTRINSIC)
	_mm_prefetch(static_cast<const char*>(address), _MM_HINT_T0);
#elif defined(__GNUC__) || defined(__clang__)
	__builtin_prefetch(address, 0, 3);
#else
	(void)address;
#endif
}
}

#undef EAPO_PREFETCH_X86_INTRINSIC
