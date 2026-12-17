/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifdef _WIN32
#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace winutil
{
	// Under /EHsc, call must not depend on destructors during SEH unwinding.
	template<class Call>
	bool guardedAccess(const Call& call) noexcept
	{
		__try
		{
			call();
		}
		__except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR)
			? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
		{
			return false;
		}
		return true;
	}

	// Only faults from reading inaccessible memory are recoverable here.
	template<class Call>
	bool guardedRead(const Call& call) noexcept
	{
		return guardedAccess(call);
	}

	// Use the same SEH filter, but give each write its own recovery boundary.
	template<class Call>
	bool guardedWrite(const Call& call) noexcept
	{
		return guardedAccess(call);
	}

	inline void readAt(const void* address, void* destination, size_t bytes) noexcept
	{
		std::memcpy(destination, address, bytes);
	}

	template<class T>
	T readAt(const void* address) noexcept
	{
		static_assert(std::is_trivially_copyable_v<T>);
		T value;
		std::memcpy(&value, address, sizeof(value));
		return value;
	}

	// A live, aligned buffer index can change during the copy. Load it anew
	// on both sides, including when the producer is another C++ thread.
	template<class T>
	T readAt(const void* address, std::memory_order order) noexcept
	{
		using Reference = std::atomic_ref<const T>;
		static_assert(Reference::is_always_lock_free);
		if (reinterpret_cast<uintptr_t>(address) % Reference::required_alignment != 0)
			return readAt<T>(address);
		return Reference(*static_cast<const T*>(address)).load(order);
	}
}
#endif
