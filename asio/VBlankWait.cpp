/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/VBlankWait.h"

#include "platform/windows/PointerSlotPatch.h"

#include <dxgi.h>

namespace eapo::asio
{
namespace
{
	// IUnknown has three entries and IDXGIObject four; GetDesc,
	// GetDisplayModeList and FindClosestMatchingMode come before WaitForVBlank.
	constexpr size_t waitForVBlankSlot = 10;

	HRESULT STDMETHODCALLTYPE sleepForAFrame(IDXGIOutput*)
	{
		Sleep(16);
		return S_OK;
	}
}

VBlankWait ensureVBlankWait(IDXGIOutput& output) noexcept
{
	if (output.WaitForVBlank() == S_OK)
		return VBlankWait::Works;
	void** vtable = *reinterpret_cast<void***>(&output);
	void** slot = vtable + waitForVBlankSlot;
	winutil::PointerSlotPatch patch = winutil::patchPointerSlot(slot, *slot, reinterpret_cast<void*>(&sleepForAFrame));
	if (!patch)
		return VBlankWait::NotReplaced;
	// Released, so nothing puts the failing entry back while plug-ins run.
	patch.release();
	return VBlankWait::Replaced;
}
}
