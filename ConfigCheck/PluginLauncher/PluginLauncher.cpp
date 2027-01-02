/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	eqapo-xt.exe, the program inside the Claude plug-in
	(ConfigCheck/claude-plugin/programs). A plug-in that comes from claude.ai
	is a copy of a folder in this repository, so it cannot know where the
	equalizer is installed. This program looks that up in the registry and
	starts the installed ConfigCheck.exe with its own arguments, input and
	output. The check is thereby always the one of the engine that plays.

	It has two answers of its own. "reference" prints the command reference of
	the installed version. "hook" on a computer without the equalizer says
	nothing and succeeds, because the plug-in follows the account to every
	computer and must not disturb the work there.

	The program is built and committed by Build-PluginLauncher.ps1.
*/

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlwapi.h>

#include <cstdio>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <io.h>

#include "platform/windows/Win32Resource.h"

namespace
{
// Claude Code reads 2 from a hook as "refuse", so nothing here uses it.
constexpr int success = 0;
constexpr int failed = 3;

int fail(const char* reason)
{
	std::fprintf(stderr, "%s\n", reason);
	return failed;
}

// The folder of the installed programs; empty without an installation.
std::wstring installationFolder()
{
	constexpr auto key = L"SOFTWARE\\EqualizerAPO";
	constexpr auto value = L"InstallPath";
	constexpr DWORD flags = RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY;
	DWORD bytes = 0;
	if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, flags, nullptr, nullptr, &bytes) != ERROR_SUCCESS)
		return {};
	std::wstring folder(bytes / sizeof(wchar_t), L'\0');
	if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, flags, nullptr, folder.data(), &bytes) != ERROR_SUCCESS)
		return {};
	folder.resize(std::wcslen(folder.c_str()));
	return folder;
}

int printFile(const std::wstring& path)
{
	const winutil::UniqueHandle file(CreateFileW(path.c_str(), GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
	if (!file)
		return fail("The installed Equalizer APO XT has no command reference. It needs version 2.119 or newer.");
	char buffer[16384];
	DWORD count = 0;
	for (;;)
	{
		if (!ReadFile(file.get(), buffer, sizeof(buffer), &count, nullptr))
			return fail("Could not read the installed command reference.");
		if (count == 0)
			return std::fflush(stdout) == 0 ? success : failed;
		if (std::fwrite(buffer, 1, count, stdout) != count)
			return failed;
	}
}

int runInstalled(const std::wstring& program)
{
	std::wstring commandLine = L"\"" + program + L"\" " + PathGetArgsW(GetCommandLineW());
	STARTUPINFOW startup = {sizeof(startup)};
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
	startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);

	// Claude Code ends a hook that takes too long. The job makes the checker
	// end with this program instead of staying behind.
	const winutil::UniqueHandle job(CreateJobObjectW(nullptr, nullptr));
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	if (job)
		SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits));

	PROCESS_INFORMATION started = {};
	if (!CreateProcessW(program.c_str(), commandLine.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr,
		&startup, &started))
		return fail("The installed ConfigCheck.exe could not be started.");
	const winutil::UniqueHandle process(started.hProcess);
	const winutil::UniqueHandle thread(started.hThread);
	if (job)
		AssignProcessToJobObject(job.get(), process.get());
	ResumeThread(thread.get());
	WaitForSingleObject(process.get(), INFINITE);
	DWORD code = failed;
	GetExitCodeProcess(process.get(), &code);
	return static_cast<int>(code);
}
}

int wmain(int argumentCount, wchar_t** arguments)
{
	const std::wstring_view command = argumentCount > 1 ? arguments[1] : L"";
	const std::wstring folder = installationFolder();
	const std::wstring program = folder + L"\\ConfigCheck.exe";
	if (folder.empty() || GetFileAttributesW(program.c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		if (command == L"hook")
			return success;
		return fail("Equalizer APO XT 2.119 or newer is not installed on this computer.");
	}
	if (command == L"reference")
	{
		_setmode(_fileno(stdout), _O_BINARY);
		return printFile(folder + L"\\claude-plugin\\skills\\config\\reference.md");
	}
	return runInstalled(program);
}
