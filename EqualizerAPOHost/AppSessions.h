/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <memory>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace eapo::host
{
	// The audio sessions of one playback endpoint, seen from the host's MTA
	// thread. Callbacks only signal changed(); every query runs on the owner's
	// thread.
	class AppSessions
	{
	public:
		AppSessions() noexcept;
		~AppSessions(); // unregisters every notification it registered
		AppSessions(const AppSessions&) = delete;
		AppSessions& operator=(const AppSessions&) = delete;

		HRESULT open(const std::wstring& endpointGuid);
		HANDLE changed() const noexcept; // auto-reset; set on session creation and on any state change
		// Re-enumerates the sessions, registers state notifications on any it
		// has not seen, and reports whether one owned by another process is
		// active. A session whose process id cannot be read counts as another
		// process's. Failures return the HRESULT and leave otherActive false.
		HRESULT otherActive(bool& active);

	private:
		struct Impl;
		std::unique_ptr<Impl> impl_;
	};
}
