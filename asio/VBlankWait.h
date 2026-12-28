/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

struct IDXGIOutput;

namespace eapo::asio
{
	enum class VBlankWait { Works, Replaced, NotReplaced };

	// Wine's IDXGIOutput::WaitForVBlank returns E_NOTIMPL. Plug-ins built on
	// recent JUCE repaint only after that call returned S_OK, so their editor
	// draws once and never changes again. When the call on this output fails,
	// its vtable entry is replaced, for every output of that class and until the
	// process ends, with one that sleeps for about a frame and returns S_OK.
	// The caller keeps the module that holds the vtable loaded.
	VBlankWait ensureVBlankWait(IDXGIOutput& output) noexcept;
}
