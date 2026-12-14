/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifdef _WIN32
#include <cstdint>

#include "platform/windows/Win32Resource.h"
#include "runtime/lifetime/ScopeExit.h"

namespace winutil
{
	struct PointerSlotState
	{
		void** slot = nullptr;
		void* original = nullptr;
		void* replacement = nullptr;
		bool operator==(const PointerSlotState&) const noexcept = default;
	};

	struct PointerSlotPatchTraits
	{
		using resource_type = PointerSlotState;
		static resource_type invalid() noexcept { return {}; }
		static bool isValid(const resource_type& value) noexcept { return value.slot != nullptr; }

		// The owner keeps the page mapped and serializes protection changes on it.
		static bool exchange(void** slot, void* expected, void* replacement) noexcept
		{
			DWORD previous = 0;
			if (!slot || reinterpret_cast<uintptr_t>(slot) % alignof(void*) != 0
				|| !VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &previous))
				return false;
			SCOPE_EXIT
			{
				DWORD ignored = 0;
				VirtualProtect(slot, sizeof(*slot), previous, &ignored);
			};
			return InterlockedCompareExchangePointer(slot, replacement, expected) == expected;
		}

		static void close(const resource_type& value) noexcept
		{
			exchange(value.slot, value.replacement, value.original);
		}
	};

	using PointerSlotPatch = UniqueResource<PointerSlotPatchTraits>;

	inline PointerSlotPatch patchPointerSlot(void** slot, void* expected, void* replacement) noexcept
	{
		if (!PointerSlotPatchTraits::exchange(slot, expected, replacement))
			return {};
		return PointerSlotPatch({slot, expected, replacement});
	}
}
#endif
