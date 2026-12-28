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

struct IAudioSessionManager2;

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
		HRESULT open(IAudioSessionManager2* manager);
		HANDLE changed() const noexcept; // auto-reset; set on session creation and on any state change
		// Reports whether a session owned by another process is active, taking in
		// the sessions created since the last call. A session whose process id
		// cannot be read counts as another process's. Failures return the HRESULT
		// and leave active false.
		HRESULT otherActive(bool& active);

	private:
		struct Impl;
		std::unique_ptr<Impl> impl_;
	};
}
