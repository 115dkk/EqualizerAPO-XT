/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/ConfigFileReference.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <sys/stat.h>

#include "filters/ConfigPathPolicy.h"
#include "runtime/errors/WideError.h"
#include "text/WideString.h"

namespace
{
std::wstring unquote(const std::wstring& value)
{
	if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
		return value.substr(1, value.size() - 2);
	return value;
}

std::wstring expandEnvironmentStrings(const std::wstring& value)
{
	std::wstring result;
	for (size_t index = 0; index < value.size();)
	{
		if (value[index] != L'%')
		{
			result.push_back(value[index++]);
			continue;
		}
		const size_t end = value.find(L'%', index + 1);
		if (end == std::wstring::npos)
		{
			result.append(value, index, std::wstring::npos);
			break;
		}
		const std::wstring name = value.substr(index + 1, end - index - 1);
		const std::string narrowName = text::toUtf8(name);
		const char* replacement = std::getenv(narrowName.c_str());
		if (replacement != nullptr)
			result += text::fromUtf8(replacement);
		else
			result.append(value, index, end - index + 1);
		index = end + 1;
	}
	return result;
}

bool windowsAbsolute(const std::wstring& value)
{
	return value.size() >= 3 && std::iswalpha(value[0]) && value[1] == L':'
		&& (value[2] == L'\\' || value[2] == L'/');
}

std::wstring dirname(const std::wstring& value)
{
	const size_t separator = value.find_last_of(L"\\/");
	return separator == std::wstring::npos ? L"" : value.substr(0, separator);
}

std::wstring joinWritten(const std::wstring& base, const std::wstring& child)
{
	const wchar_t separator = base.find(L'\\') != std::wstring::npos ? L'\\' : L'/';
	return base.empty() ? child : base + separator + child;
}
}

ConfigFileReference::Target::operator bool() const
{
	return refusal.empty() && path.leaf() != platform::invalidFileHandle;
}

std::wstring ConfigFileReference::Target::problem(const wchar_t* what) const
{
	if (!refusal.empty())
		return refusal;
	if (path.empty())
		return L"No " + std::wstring(what) + L" was given";
	if (static_cast<bool>(*this))
		return L"";
	const int code = static_cast<int>(error == ERROR_SUCCESS ? EACCES : error);
	return L"The " + std::wstring(what) + L" \"" + path.path()
		+ L"\" could not be opened: " + text::fromUtf8(std::strerror(code))
		+ L" (errno " + std::to_wstring(code) + L")";
}

std::wstring ConfigFileReference::normalize(const std::wstring& written)
{
	return expandEnvironmentStrings(unquote(text::trim(written)));
}

std::wstring ConfigFileReference::resolve(const std::wstring& configPath, const std::wstring& written)
{
	const std::wstring value = normalize(written);
	if (value.empty())
		return L"";
	if (windowsAbsolute(value))
		return value;
	const std::filesystem::path path(text::toUtf8(value));
	if (path.is_absolute())
		return text::fromUtf8(path.lexically_normal().string());
	if (windowsAbsolute(configPath))
		return joinWritten(dirname(configPath), value);
	const std::filesystem::path base(text::toUtf8(dirname(configPath)));
	return text::fromUtf8((base / path).lexically_normal().string());
}

std::wstring ConfigFileReference::resolveLibrary(const std::wstring& pluginFolder, const std::wstring& reference)
{
	if (reference.empty() || windowsAbsolute(reference) || reference.front() == L'/' || reference.front() == L'\\')
		return reference;
	return joinWritten(pluginFolder.empty() ? L"" : pluginFolder.substr(0, pluginFolder.find_last_not_of(L"\\/") + 1), reference);
}

ConfigFileReference::Target ConfigFileReference::target(const std::wstring& configPath, const std::wstring& written)
{
	return ConfigPathPolicy::judge(resolve(configPath, written), configPath);
}

ConfigFileReference::Target ConfigFileReference::library(const std::wstring& pluginFolder,
	const std::wstring& reference, const std::wstring& configPath)
{
	return ConfigPathPolicy::judge(resolveLibrary(pluginFolder, reference), configPath, true);
}

platform::FileHandle JudgedPath::leaf() const
{
	if (file == platform::invalidFileHandle)
		return platform::invalidFileHandle;
	struct stat info{};
	return fstat(file, &info) == 0 && S_ISREG(info.st_mode) ? file : platform::invalidFileHandle;
}
