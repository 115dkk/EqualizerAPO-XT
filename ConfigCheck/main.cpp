/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	ConfigCheck.exe: says which lines of a configuration the engine will not do
	as written. People and scripts use "check"; Claude Code runs "hook" around
	its file edits and "claude-plugin" to get the plug-in (issue #642).
*/

#include <cstdio>
#include <exception>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include <fcntl.h>
#include <io.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

#include "ClaudePlugin.h"
#include "ConfigChecker.h"
#include "EditReview.h"
#include "devices/AbstractAPOInfo.h"
#include "devices/DeviceAPOInfo.h"
#include "platform/windows/WindowsPath.h"
#include "services/logging/Logging.h"
#include "services/registry/RegistryError.h"
#include "services/registry/RegistryPaths.h"
#include "runtime/errors/WideError.h"
#include "text/WideString.h"
#include "version.h"

namespace
{
using eapo::configcheck::CheckReport;
using eapo::configcheck::CheckRequest;

// Exit codes. Claude Code reads 2 from a hook as "refuse", so nothing here
// uses it: a refusal is said in the hook's JSON, and a hook that fails must not
// keep anyone from saving.
constexpr int success = 0;
constexpr int foundErrors = 1;
constexpr int failed = 3;

void print(FILE* stream, const std::wstring& text)
{
	const std::string bytes = text::toUtf8(text) + "\n";
	std::fwrite(bytes.data(), 1, bytes.size(), stream);
}

// The registry's configuration folder, or the one --folder names in its place.
std::wstring configFolder(const std::wstring& chosen)
{
	if (!chosen.empty())
		return std::filesystem::absolute(chosen).wstring();
	try
	{
		return systemRegistry().readValue(APP_REGPATH, configPathValueName);
	}
	catch (const RegistryError&)
	{
		return {};
	}
}

std::wstring userFolder()
{
	return pathutil::joinPath(pathutil::environmentVariable(L"LOCALAPPDATA"), L"EqualizerAPO");
}

std::vector<std::wstring> deviceStrings()
{
	std::vector<std::wstring> names;
	const bool initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
	for (const bool input : {false, true})
	{
		try
		{
			for (const auto& device : DeviceAPOInfo::loadAllInfos(input))
				names.push_back(device->getDeviceString());
		}
		catch (const WideError&)
		{
			// The other direction can still be listed.
		}
	}
	if (initialized)
		CoUninitialize();
	return names;
}

std::string readStandardInput()
{
	std::string input;
	char buffer[65536];
	size_t count = 0;
	while ((count = std::fread(buffer, 1, sizeof(buffer), stdin)) != 0)
		input.append(buffer, count);
	return input;
}

int check(const std::wstring& folder, const std::vector<std::wstring>& arguments)
{
	const std::wstring root = folder.empty() ? std::wstring() : pathutil::joinPath(folder, L"config.txt");
	std::vector<std::wstring> files = arguments;
	if (files.empty() && !root.empty())
		files.push_back(root);
	if (files.empty())
	{
		print(stderr, L"Name a configuration file. Equalizer APO is not set up on this computer, so there is no config.txt to check.");
		return failed;
	}

	int result = success;
	for (const std::wstring& file : files)
	{
		CheckRequest request;
		request.file = std::filesystem::absolute(file).wstring();
		request.root = root;
		request.extent = eapo::configcheck::Extent::WithIncludes;
		request.deviceStrings = deviceStrings;
		const CheckReport report = eapo::configcheck::checkConfiguration(request);
		if (!report.readProblem.empty())
		{
			print(stderr, report.readProblem);
			result = failed;
			continue;
		}
		if (report.findings.empty())
			print(stdout, file + L": no problems found.");
		else
			print(stdout, eapo::configcheck::describe(report.findings));
		if (report.hasErrors() && result == success)
			result = foundErrors;
	}
	return result;
}

int hook(const std::wstring& folder)
{
	eapo::configcheck::ReviewSetup setup;
	setup.configFolder = folder;
	const std::wstring pluginData = pathutil::environmentVariable(L"CLAUDE_PLUGIN_DATA");
	setup.stateFolder = pathutil::joinPath(pluginData.empty() ? userFolder() : pluginData, L"snapshots");
	setup.deviceStrings = deviceStrings;
	const std::string output = eapo::configcheck::answerHookEvent(readStandardInput(), setup);
	std::fwrite(output.data(), 1, output.size(), stdout);
	return success;
}

int claudePlugin()
{
	if (pathutil::environmentVariable(L"LOCALAPPDATA").empty())
		throw std::runtime_error("LOCALAPPDATA is not set, so there is no folder for the plug-in");
	const std::wstring target = pathutil::joinPath(userFolder(), L"claude-plugin");
	eapo::configcheck::writeClaudePlugin(pathutil::joinPath(pathutil::exeDirectory(), L"claude-plugin"),
		target, pathutil::exePath());
	print(stdout, target);
	return success;
}

int info(const std::wstring& folder)
{
	if (folder.empty())
	{
		print(stderr, L"Equalizer APO is not set up on this computer: the registry names no configuration folder.");
		return failed;
	}
	print(stdout, L"The equalizer reads " + pathutil::joinPath(folder, L"config.txt")
		+ L"\nDevices, by the names that Device: patterns are compared with:");
	for (const std::wstring& name : deviceStrings())
		print(stdout, L"  " + name);
	return success;
}

int usage(FILE* stream)
{
	print(stream, L"ConfigCheck " + eapoDisplayVersionW()
		+ L"\n\n"
		L"ConfigCheck check [<file>...]  Lists the lines the equalizer will not do as written, in the\n"
		L"                               files and what they include. Without a file: config.txt.\n"
		L"                               Exit code 0: no errors, 1: errors, 3: could not check.\n"
		L"ConfigCheck info               Prints the configuration file and the names of the devices\n"
		L"                               that Device: patterns are compared with.\n"
		L"ConfigCheck hook               Answers one Claude Code hook event from standard input.\n"
		L"ConfigCheck claude-plugin      Writes the Claude Code plug-in and prints its folder.\n\n"
		L"--folder <folder> in front of a command replaces the configuration folder of this computer.");
	return stream == stdout ? success : failed;
}

int run(std::vector<std::wstring> arguments)
{
	std::wstring chosenFolder;
	if (arguments.size() >= 2 && arguments.front() == L"--folder")
	{
		chosenFolder = arguments[1];
		arguments.erase(arguments.begin(), arguments.begin() + 2);
	}
	if (arguments.empty())
		return usage(stderr);
	const std::wstring command = arguments.front();
	if (command == L"check")
		return check(configFolder(chosenFolder), {std::next(arguments.begin()), arguments.end()});
	if (arguments.size() != 1)
		return usage(stderr);
	if (command == L"hook")
		return hook(configFolder(chosenFolder));
	if (command == L"claude-plugin")
		return claudePlugin();
	if (command == L"info")
		return info(configFolder(chosenFolder));
	return usage(command == L"--help" || command == L"-h" || command == L"/?" || command == L"--version" ? stdout : stderr);
}
}

int wmain(int argumentCount, wchar_t** arguments)
{
	// What the hook prints is JSON for a program, so nothing may translate it.
	_setmode(_fileno(stdin), _O_BINARY);
	_setmode(_fileno(stdout), _O_BINARY);
	_setmode(_fileno(stderr), _O_BINARY);
	// Only for a person at a console: a hook shares its console with the AI's
	// program, which must not find it changed.
	const UINT consoleCodePage = _isatty(_fileno(stdout)) != 0 ? GetConsoleOutputCP() : 0;
	if (consoleCodePage != 0)
		SetConsoleOutputCP(CP_UTF8);

	// The engine logs what it rejects. Here the findings say it, and neither
	// the output nor the equalizer's own log is the place for it.
	FILE* nowhere = nullptr;
	if (_wfopen_s(&nowhere, L"NUL", L"w") == 0)
		Logging::useStream(nowhere, false, false, false);

	int result = failed;
	try
	{
		result = run({arguments + 1, arguments + argumentCount});
	}
	catch (const std::exception& e)
	{
		print(stderr, L"ConfigCheck: " + text::fromUtf8(e.what()));
	}
	std::fflush(stdout);
	if (consoleCodePage != 0)
		SetConsoleOutputCP(consoleCodePage);
	return result;
}
