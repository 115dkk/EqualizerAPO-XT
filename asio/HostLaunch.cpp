/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/HostLaunch.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "asio/HostProtocol.h"
#include "platform/windows/Win32Resource.h"
#include "services/logging/Logging.h"
#include "services/shell/UnelevatedLaunch.h"

namespace eapo::asio::HostLaunch
{
	namespace
	{
		// Digits only. A whole number above the range is held to the maximum, as
		// the control server holds every linger value it is given: the wrapper
		// passes a LingerMs someone set by hand in the registry here unchanged.
		bool parseLinger(const wchar_t* text, uint32_t& value) noexcept
		{
			if (text == nullptr || *text == L'\0')
				return false;
			uint32_t parsed = 0;
			for (const wchar_t* character = text; *character != L'\0'; character++)
			{
				if (*character < L'0' || *character > L'9')
					return false;
				const uint32_t digit = static_cast<uint32_t>(*character - L'0');
				parsed = parsed > (maxLingerMs - digit) / 10 ? maxLingerMs : parsed * 10 + digit;
			}
			value = parsed;
			return true;
		}
	}
	Arguments parseCommandLine(int argc, wchar_t* const* argv)
	{
		Arguments arguments;
		for (int i = 1; i < argc; i++)
		{
			const std::wstring key = argv[i];
			if (key == endpointFlag && i + 1 < argc)
				arguments.endpoint = argv[++i];
			else if (key == lingerFlag && i + 1 < argc)
			{
				const wchar_t* value = argv[++i];
				uint32_t lingerMs = 0;
				if (parseLinger(value, lingerMs))
					arguments.lingerMs = lingerMs;
				else
					LogFStatic(L"ASIO host: ignoring command-line argument %s %s; using %u ms", lingerFlag, value,
						defaultLingerMs);
			}
			else if (key == residentFlag)
				arguments.resident = true;
			else if (key == editPipeFlag)
				arguments.editPipe = true;
			else
				LogFStatic(L"ASIO host: ignoring unknown command-line argument %s", key.c_str());
		}
		if (arguments.endpoint.empty())
			arguments.endpoint = HostNames::defaultEndpoint();
		return arguments;
	}

	// commandLine is taken by value: CreateProcessW may write into the buffer.
	LaunchResult launch(const std::wstring& executable, std::wstring commandLine, bool unelevated) noexcept
	{
		if (unelevated)
		{
			const auto result = winutil::launchUnelevated(executable, std::move(commandLine), CREATE_NO_WINDOW);
			return {result.error, result.processId};
		}
		STARTUPINFOW startup = {};
		startup.cb = sizeof(startup);
		PROCESS_INFORMATION process = {};
		// A caller's environment and working directory are not the host's
		// business; only the executable's folder matters for its DLLs.
		const std::wstring workingDirectory = executable.substr(0, executable.find_last_of(L"\\/"));
		if (!CreateProcessW(executable.c_str(), commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
			workingDirectory.c_str(), &startup, &process))
		{
			LaunchResult result;
			result.error = GetLastError();
			return result;
		}
		winutil::UniqueHandle threadHandle(process.hThread);
		winutil::UniqueHandle processHandle(process.hProcess);
		LaunchResult result;
		result.processId = process.dwProcessId;
		return result;
	}
}
