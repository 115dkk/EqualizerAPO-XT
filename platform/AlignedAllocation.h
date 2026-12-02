/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>
#include <cstdlib>

#ifdef _WIN32
#include <malloc.h>
#endif

namespace platform
{
inline void* allocateAligned(std::size_t size, std::size_t alignment) noexcept
{
#ifdef _WIN32
	return _aligned_malloc(size, alignment);
#else
	void* result = nullptr;
	return posix_memalign(&result, alignment, size) == 0 ? result : nullptr;
#endif
}

inline void freeAligned(void* pointer) noexcept
{
#ifdef _WIN32
	_aligned_free(pointer);
#else
	std::free(pointer);
#endif
}
}
