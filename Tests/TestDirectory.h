/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <algorithm>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cstdlib>
#include <filesystem>
#include <unistd.h>
#include "text/WideString.h"
#endif

namespace test
{
class TestDirectory
{
public:
	explicit TestDirectory(const std::wstring& suiteName)
	{
#ifdef _WIN32
		wchar_t tempPath[MAX_PATH] = {};
		DWORD length = GetTempPathW(MAX_PATH, tempPath);
		path_ = (length > 0 && length < MAX_PATH) ? tempPath : L".\\";
		path_ += suiteName + L"-" + std::to_wstring(GetCurrentProcessId());
		CreateDirectoryW(path_.c_str(), nullptr);
#else
		const char* temporary = std::getenv("TMPDIR");
		path_ = text::fromUtf8(temporary == nullptr ? "/data/local/tmp" : temporary)
			+ L"/" + suiteName + L"-" + std::to_wstring(getpid());
		std::filesystem::create_directories(text::toUtf8(path_));
#endif
	}

	const std::wstring& path() const { return path_; }
	std::wstring trackFile(const std::wstring& fileName)
	{
#ifdef _WIN32
		std::wstring full = path_ + L"\\" + fileName;
#else
		std::wstring nativeName = fileName;
		std::replace(nativeName.begin(), nativeName.end(), L'\\', L'/');
		std::wstring full = path_ + L"/" + nativeName;
#endif
		files_.push_back(full);
		return full;
	}
	void track(const std::wstring& fullPath) { files_.push_back(fullPath); }
	std::wstring subdirectory(const std::wstring& name)
	{
#ifdef _WIN32
		std::wstring full = path_ + L"\\" + name;
		CreateDirectoryW(full.c_str(), nullptr);
#else
		std::wstring nativeName = name;
		std::replace(nativeName.begin(), nativeName.end(), L'\\', L'/');
		std::wstring full = path_ + L"/" + nativeName;
		std::filesystem::create_directories(text::toUtf8(full));
#endif
		directories_.push_back(full);
		return full;
	}
	void trackDirectory(const std::wstring& fullPath) { directories_.push_back(fullPath); }
	void removeAll()
	{
#ifdef _WIN32
		for (const std::wstring& file : files_) DeleteFileW(file.c_str());
		std::stable_sort(directories_.begin(), directories_.end(),
			[](const std::wstring& left, const std::wstring& right) { return left.size() > right.size(); });
		for (const std::wstring& directory : directories_) RemoveDirectoryW(directory.c_str());
		RemoveDirectoryW(path_.c_str());
#else
		std::error_code error;
		std::filesystem::remove_all(text::toUtf8(path_), error);
#endif
		files_.clear();
		directories_.clear();
	}
private:
	std::wstring path_;
	std::vector<std::wstring> files_;
	std::vector<std::wstring> directories_;
};
}
