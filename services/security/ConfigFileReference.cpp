/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include <filesystem>
#include "text/WideString.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <Shlwapi.h>

#include "services/security/ConfigPathPolicy.h"
#include "services/security/ConfigFileReference.h"
#include "platform/windows/Win32Error.h"

using std::wstring;
namespace filesystem = std::filesystem;

namespace
{
wstring unquote(const wstring& value)
{
	if (value.length() >= 2 && value.front() == L'"' && value.back() == L'"')
		return value.substr(1, value.length() - 2);
	return value;
}

wstring expandEnvironmentStrings(const wstring& value)
{
	DWORD requiredLength = ExpandEnvironmentStringsW(value.c_str(), nullptr, 0);
	if (requiredLength == 0)
		return value;

	wstring expanded(requiredLength, L'\0');
	DWORD writtenLength = ExpandEnvironmentStringsW(value.c_str(), expanded.data(), requiredLength);
	if (writtenLength == 0 || writtenLength > requiredLength)
		return value;

	expanded.resize(writtenLength - 1);
	return expanded;
}
}

ConfigFileReference::Target::operator bool() const
{
	return refusal.empty() && path.leaf() != platform::invalidFileHandle;
}

wstring ConfigFileReference::Target::problem(const wchar_t* what) const
{
	if (!refusal.empty())
		return refusal;
	if (path.empty())
		return L"No " + wstring(what) + L" was given";
	if (static_cast<bool>(*this))
		return L"";

	const DWORD code = error == ERROR_SUCCESS ? ERROR_CANT_ACCESS_FILE : error;
	const wstring message = win32::errorMessage(code);
	return L"The " + wstring(what) + L" \"" + path.path()
		+ L"\" could not be opened: " + message;
}

wstring ConfigFileReference::normalize(const wstring& written)
{
	return expandEnvironmentStrings(unquote(text::trim(written)));
}

wstring ConfigFileReference::resolve(const wstring& configPath, const wstring& written)
{
	wstring value = normalize(written);
	if (value.empty())
		return L"";

	filesystem::path path(value);
	if (path.is_absolute())
		return path.lexically_normal().wstring();

	filesystem::path basePath(configPath);
	basePath.remove_filename();
	return (basePath / path).lexically_normal().wstring();
}

wstring ConfigFileReference::resolveLibrary(const wstring& pluginFolder, const wstring& reference)
{
	if (reference.empty())
		return L"";
	if (!PathIsRelativeW(reference.c_str()))
		return reference;

	wstring folder = pluginFolder;
	while (!folder.empty() && (folder.back() == L'\\' || folder.back() == L'/'))
		folder.pop_back();
	return folder + L"\\" + reference;
}

ConfigFileReference::Target ConfigFileReference::target(const wstring& configPath, const wstring& written)
{
	return ConfigPathPolicy::judge(resolve(configPath, written), configPath);
}

ConfigFileReference::Target ConfigFileReference::library(const wstring& pluginFolder, const wstring& reference,
	const wstring& configPath)
{
	return ConfigPathPolicy::judge(resolveLibrary(pluginFolder, reference), configPath, true);
}

platform::FileHandle JudgedPath::leaf() const
{
	if (file == platform::invalidFileHandle)
		return platform::invalidFileHandle;
	FILE_ATTRIBUTE_TAG_INFO info = {};
	if (!GetFileInformationByHandleEx(file, FileAttributeTagInfo, &info, sizeof(info)))
		return platform::invalidFileHandle;
	// A writer may set reparse data in place after judgment. Never follow it,
	// and do not hand even a no-follow leaf to a reader once it became a link.
	if ((info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0
		|| ((info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && IsReparseTagNameSurrogate(info.ReparseTag)))
	{
		SetLastError(ERROR_CANT_ACCESS_FILE);
		return platform::invalidFileHandle;
	}
	return file;
}
