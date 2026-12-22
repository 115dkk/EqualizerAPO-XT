/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2024  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <string>
#include <vector>

#include "platform/windows/Win32Resource.h"
#include "runtime/errors/WideError.h"

class WindowsServiceControl
{
public:
	static void restart(const std::wstring& serviceName, unsigned timeoutMs = 30000);
	static bool stop(const std::wstring& serviceName, unsigned timeoutMs, bool* wasActive = nullptr);
	static void start(const std::wstring& serviceName, unsigned timeoutMs);
	// Captures active dependents before stopping any of them. The output survives
	// a partial stop failure so the caller can restore them in reverse order.
	static void stopWithDependents(const std::wstring& serviceName, unsigned timeoutMs,
		bool* wasActive, std::vector<std::wstring>& activeDependents);
	static std::vector<std::wstring> stoppedAutoStartDependents(const std::wstring& serviceName);
};

class WindowsService
{
public:
	WindowsService(SC_HANDLE scManager, const std::wstring& serviceName, DWORD desiredAccess);
	virtual ~WindowsService() = default;
	DWORD getState();
	void waitFor(DWORD state, ULONGLONG deadline);
	// Waits until the service has stopped. The Windows audio service is ended
	// by force when it is stuck stopping (see the definition).
	void waitForStop(ULONGLONG deadline);
	void start();
	DWORD stop();
	std::vector<std::wstring> getActiveDependentServices();
	std::vector<std::wstring> getDependentServices(DWORD serviceState);
	DWORD getStartType();

private:
	SERVICE_STATUS_PROCESS queryStatus();
	void endStuckProcess();
	void fail(const std::wstring& functionName, DWORD error);

	winutil::UniqueServiceHandle serviceHandle;
	std::wstring serviceName;
};

class WindowsServiceError : public WideError
{
public:
	WindowsServiceError(const std::wstring& message)
		: WideError(message)
	{
	}
};
