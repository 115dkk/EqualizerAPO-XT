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

#include "stdafx.h"
#include "platform/windows/Win32Error.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <optional>

#include "diagnostics/performance/PrecisionTimer.h"
#include "services/logging/Logging.h"
#include "services/windows/AudioServiceNames.h"
#include "services/windows/WindowsService.h"
#include "services/windows/ServiceWait.h"
#include "platform/windows/TokenPrivilege.h"
#include "platform/windows/Win32Resource.h"

using std::make_shared;
using std::shared_ptr;
using std::vector;
using std::wstring;

namespace
{
winutil::UniqueServiceHandle openManager()
{
	winutil::UniqueServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
	if (!manager)
		throw WindowsServiceError(L"OpenSCManager failed (" + win32::errorMessage(GetLastError()) + L")");
	return manager;
}

void stopAndWait(WindowsService& service, ULONGLONG deadline)
{
	DWORD state = service.getState();
	if (state == SERVICE_START_PENDING)
	{
		service.waitFor(SERVICE_RUNNING, deadline);
		state = SERVICE_RUNNING;
	}
	if (state != SERVICE_STOPPED && state != SERVICE_STOP_PENDING)
		service.stop();
	service.waitForStop(deadline);
}

void startAndWait(WindowsService& service, ULONGLONG deadline)
{
	DWORD state = service.getState();
	if (state == SERVICE_STOP_PENDING)
	{
		service.waitForStop(deadline);
		state = SERVICE_STOPPED;
	}
	if (state != SERVICE_RUNNING && state != SERVICE_START_PENDING)
		service.start();
	service.waitFor(SERVICE_RUNNING, deadline);
}
}

bool WindowsServiceControl::stop(const wstring& serviceName, unsigned timeoutMs, bool* wasActive)
{
	auto manager = openManager();
	WindowsService service(manager.get(), serviceName, SERVICE_STOP | SERVICE_QUERY_STATUS);
	const bool active = service.getState() != SERVICE_STOPPED;
	if (wasActive != nullptr)
		*wasActive = active;
	stopAndWait(service, GetTickCount64() + timeoutMs);
	return active;
}

void WindowsServiceControl::stopWithDependents(const wstring& serviceName, unsigned timeoutMs,
	bool* wasActive, vector<wstring>& activeDependents)
{
	const ULONGLONG deadline = GetTickCount64() + timeoutMs;
	auto manager = openManager();
	WindowsService service(manager.get(), serviceName,
		SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_ENUMERATE_DEPENDENTS);
	const bool active = service.getState() != SERVICE_STOPPED;
	if (wasActive != nullptr)
		*wasActive = active;
	activeDependents = service.getActiveDependentServices();
	// EnumDependentServices returns reverse start order, including pending
	// transitions. Every dependent and the parent share this one deadline.
	for (const auto& name : activeDependents)
	{
		WindowsService dependent(manager.get(), name, SERVICE_STOP | SERVICE_QUERY_STATUS);
		stopAndWait(dependent, deadline);
	}
	stopAndWait(service, deadline);
}

void WindowsServiceControl::start(const wstring& serviceName, unsigned timeoutMs)
{
	auto manager = openManager();
	WindowsService service(manager.get(), serviceName, SERVICE_START | SERVICE_QUERY_STATUS);
	startAndWait(service, GetTickCount64() + timeoutMs);
}

vector<wstring> WindowsServiceControl::stoppedAutoStartDependents(const wstring& serviceName)
{
	auto manager = openManager();
	WindowsService service(manager.get(), serviceName, SERVICE_ENUMERATE_DEPENDENTS);
	vector<wstring> result;
	for (const auto& name : service.getDependentServices(SERVICE_INACTIVE))
	{
		// One service whose configuration cannot be read must not keep the
		// others from being restarted; it is left as it is.
		try
		{
			WindowsService dependent(manager.get(), name, SERVICE_QUERY_CONFIG);
			if (dependent.getStartType() == SERVICE_AUTO_START)
				result.push_back(name);
		}
		catch (const WindowsServiceError&)
		{
		}
	}
	std::reverse(result.begin(), result.end());
	return result;
}

void WindowsServiceControl::restart(const wstring& serviceName, unsigned timeoutMs)
{
	auto manager = openManager();
	const ULONGLONG deadline = GetTickCount64() + timeoutMs;
	vector<shared_ptr<WindowsService>> services;
	auto mainService = make_shared<WindowsService>(manager.get(), serviceName,
		SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_ENUMERATE_DEPENDENTS);
	services.push_back(mainService);
	if (mainService->getState() == SERVICE_RUNNING)
	{
		for (const auto& name : mainService->getActiveDependentServices())
			services.insert(prev(services.end()), make_shared<WindowsService>(manager.get(), name,
				SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS));
	}
	for (const auto& service : services)
		stopAndWait(*service, deadline);
	for (auto it = services.rbegin(); it != services.rend(); ++it)
		startAndWait(**it, deadline);
}

WindowsService::WindowsService(SC_HANDLE scManager, const std::wstring& serviceName, DWORD desiredAccess)
	: serviceName(serviceName)
{
	serviceHandle.reset(OpenServiceW(scManager, serviceName.c_str(), desiredAccess));
	if (!serviceHandle)
		fail(L"OpenService", GetLastError());
}

void WindowsService::waitFor(DWORD state, ULONGLONG deadline)
{
	if (!servicecontrol::waitFor(state, deadline, [this] {return getState();},
		[] {return GetTickCount64();}, [](ULONGLONG delay) {Sleep(static_cast<DWORD>(delay));}))
		throw WindowsServiceError(L"Service transition timed out on service \"" + serviceName + L"\"");
}

void WindowsService::waitForStop(ULONGLONG deadline)
{
	// Versions 2.94.1 to 2.111.0 could leave millions of session records in the
	// audio service (EqualizerAPOHost/AppSessions.cpp says how), and a service
	// that has to discard them stays in "stopping" for a very long time. The
	// update that brings the correction would hang on it as every other restart
	// does, so the audio service, and only that one, is ended when it does not
	// stop. A healthy one takes well under a second.
	const ULONGLONG now = GetTickCount64();
	ULONGLONG patience = deadline;
	if (_wcsicmp(serviceName.c_str(), audioServiceName) == 0 && now < deadline)
		patience = now + (std::min)((deadline - now) * 2 / 3, 10000ull);
	if (!servicecontrol::waitForStop<DWORD>(SERVICE_STOPPED, patience, deadline, [this] {return getState();},
		[this] {endStuckProcess();}, [] {return GetTickCount64();},
		[](ULONGLONG delay) {Sleep(static_cast<DWORD>(delay));}))
		throw WindowsServiceError(L"Service transition timed out on service \"" + serviceName + L"\"");
}

void WindowsService::endStuckProcess()
{
	const SERVICE_STATUS_PROCESS before = queryStatus();
	// Never a process other services share.
	if (before.dwCurrentState != SERVICE_STOP_PENDING || before.dwServiceType != SERVICE_WIN32_OWN_PROCESS
		|| before.dwProcessId == 0)
		return;
	std::optional<winutil::PrivilegeScope> privilege;
	try
	{
		privilege.emplace(SE_DEBUG_NAME);
	}
	catch (const WideError&)
	{
		// Opening the process below says whether it was needed.
	}
	winutil::UniqueHandle process(OpenProcess(PROCESS_TERMINATE, FALSE, before.dwProcessId));
	if (!process)
	{
		LogF(L"Service \"%s\" is stuck stopping and its process could not be opened (error %lu)", serviceName.c_str(), GetLastError());
		return;
	}
	// The process may have exited, and its id been reused, before it was opened.
	const SERVICE_STATUS_PROCESS after = queryStatus();
	if (after.dwCurrentState != SERVICE_STOP_PENDING || after.dwProcessId != before.dwProcessId)
		return;
	if (TerminateProcess(process.get(), 1))
		LogF(L"Service \"%s\" was stuck stopping; ended its process %lu", serviceName.c_str(), before.dwProcessId);
	else
		LogF(L"Service \"%s\" is stuck stopping and its process could not be ended (error %lu)", serviceName.c_str(), GetLastError());
}

DWORD WindowsService::getState()
{
	return queryStatus().dwCurrentState;
}

SERVICE_STATUS_PROCESS WindowsService::queryStatus()
{
	SERVICE_STATUS_PROCESS ssp{};
	DWORD dwBytesNeeded;
	if (!QueryServiceStatusEx(serviceHandle.get(), SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(SERVICE_STATUS_PROCESS), &dwBytesNeeded))
		fail(L"QueryServiceStatusEx", GetLastError());

	return ssp;
}

void WindowsService::start()
{
	if (!StartServiceW(serviceHandle.get(), 0, nullptr))
		fail(L"StartService", GetLastError());
}

DWORD WindowsService::stop()
{
	SERVICE_STATUS ss;
	if (!ControlService(serviceHandle.get(), SERVICE_CONTROL_STOP, &ss))
		fail(L"ControlService", GetLastError());

	return ss.dwCurrentState;
}

vector<wstring> WindowsService::getActiveDependentServices()
{
	return getDependentServices(SERVICE_ACTIVE);
}

vector<wstring> WindowsService::getDependentServices(DWORD serviceState)
{
	DWORD bytesNeeded, count;
	if (EnumDependentServicesW(serviceHandle.get(), serviceState, nullptr, 0, &bytesNeeded, &count))
		// if the call succeeds, there are no dependent services
		return vector<wstring>();

	DWORD error = GetLastError();
	if (error != ERROR_MORE_DATA)
		fail(L"EnumDependentServices", error);

	winutil::UniqueProcessHeapPtr<ENUM_SERVICE_STATUSW> dependencies(
		static_cast<LPENUM_SERVICE_STATUSW>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytesNeeded)));
	if (!dependencies)
		throw WindowsServiceError(L"HeapAlloc for EnumDependentServices failed");

	if (!EnumDependentServicesW(serviceHandle.get(), serviceState, dependencies.get(), bytesNeeded, &bytesNeeded, &count))
		fail(L"EnumDependentServices", GetLastError());

	vector<wstring> result;
	for (unsigned i = 0; i < count; i++)
		result.push_back(dependencies.get()[i].lpServiceName);

	return result;
}

DWORD WindowsService::getStartType()
{
	DWORD bytesNeeded;
	if (QueryServiceConfigW(serviceHandle.get(), nullptr, 0, &bytesNeeded))
		throw WindowsServiceError(L"QueryServiceConfig returned no service configuration for service \"" + serviceName + L"\"");
	const DWORD error = GetLastError();
	if (error != ERROR_INSUFFICIENT_BUFFER)
		fail(L"QueryServiceConfig", error);

	winutil::UniqueProcessHeapPtr<QUERY_SERVICE_CONFIGW> config(
		static_cast<LPQUERY_SERVICE_CONFIGW>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytesNeeded)));
	if (!config)
		throw WindowsServiceError(L"HeapAlloc for QueryServiceConfig failed");
	if (!QueryServiceConfigW(serviceHandle.get(), config.get(), bytesNeeded, &bytesNeeded))
		fail(L"QueryServiceConfig", GetLastError());
	return config.get()->dwStartType;
}

void WindowsService::fail(const wstring& functionName, DWORD error)
{
	throw WindowsServiceError(functionName + L" failed for service \"" + serviceName + L"\" (" + win32::errorMessage(error) + L")");
}
