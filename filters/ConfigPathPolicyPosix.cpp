/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/ConfigPathPolicy.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

#include "text/WideString.h"

bool ConfigPathPolicy::allowsOpen(const std::wstring& path, const std::wstring&,
	std::wstring& reason)
{
	reason.clear();
	return !path.empty();
}

bool ConfigPathPolicy::allowsOpen(const std::wstring& path, const std::wstring&,
	std::wstring& reason, const FileSystem&)
{
	reason.clear();
	return !path.empty();
}

ConfigFileReference::Target ConfigPathPolicy::judge(const std::wstring& path,
	const std::wstring&, bool)
{
	ConfigFileReference::Target result;
	if (path.empty())
		return result;

	std::string encoded = text::toUtf8(path);
	for (char& character : encoded)
		if (character == '\\') character = '/';
	platform::UniqueFileHandle file(open(encoded.c_str(), O_RDONLY | O_CLOEXEC));
	if (!file)
	{
		result.error = static_cast<DWORD>(errno);
		result.path.name = path;
		return result;
	}

	char canonical[PATH_MAX];
	const char* resolved = realpath(encoded.c_str(), canonical);
	const std::wstring canonicalPath = resolved == nullptr ? path : text::fromUtf8(resolved);
	result.path.name = canonicalPath;
	result.path.file = file.get();
	result.path.pins.push_back(std::move(file));
	return result;
}

std::wstring ConfigPathPolicy::remoteRoot(const std::wstring&)
{
	return L"";
}
