/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "platform/windows/Win32Error.h"

#include "ConfigurationFileReader.h"

#include <cstdint>
#include <windows.h>

#include "platform/windows/FileSharingRetry.h"
#include "services/logging/Logging.h"

namespace
{
bool configurationFileSize(HANDLE file, uint64_t& bytes)
{
	LARGE_INTEGER size = {};
	if (file == nullptr || !GetFileSizeEx(file, &size) || size.QuadPart < 0)
		return false;
	bytes = static_cast<uint64_t>(size.QuadPart);
	return true;
}

bool readBytesHandle(HANDLE file, std::string& bytes)
{
	uint64_t fileBytes = 0;
	if (!configurationFileSize(file, fileBytes))
		return false;
	if (fileBytes > configfile::kMaximumConfigurationBytes)
	{
		SetLastError(ERROR_FILE_TOO_LARGE);
		return false;
	}

	LARGE_INTEGER zero = {};
	if (!SetFilePointerEx(file, zero, nullptr, FILE_BEGIN))
		return false;

	bytes.clear();
	char buffer[8192];
	for (;;)
	{
		DWORD bytesRead = 0;
		if (!ReadFile(file, buffer, sizeof(buffer), &bytesRead, nullptr))
			return false;
		if (bytesRead == 0)
			return true;
		bytes.append(buffer, bytesRead);
	}
}

const configfile::OpenedFileAccess windowsAccess = {
	configurationFileSize,
	readBytesHandle,
	[]() -> DWORD { return GetLastError(); },
	[](DWORD error) -> std::wstring { return win32::errorMessage(error); },
	ERROR_FILE_TOO_LARGE,
	ERROR_READ_FAULT,
};

}

std::stringstream ConfigurationFileReader::readWithRetry(
	const std::wstring& path, HANDLE cancel, DWORD deadlineMilliseconds)
{
	ReadResult result = readWithRetryResult(path, cancel, deadlineMilliseconds);
	return std::move(result.stream);
}

std::stringstream ConfigurationFileReader::readWithRetry(const std::wstring& path, HANDLE cancel,
	DWORD deadlineMilliseconds, const FileSharingRetryPolicy& retryPolicy)
{
	ReadResult result = readWithRetryResult(path, cancel, deadlineMilliseconds, retryPolicy);
	return std::move(result.stream);
}

ConfigurationFileReader::ReadResult ConfigurationFileReader::readWithRetryResult(
	const std::wstring& path, HANDLE cancel, DWORD deadlineMilliseconds)
{
	return readWithRetryResult(path, cancel, deadlineMilliseconds, systemFileSharingRetryPolicy());
}

ConfigurationFileReader::ReadResult ConfigurationFileReader::readWithRetryResult(
	const std::wstring& path, HANDLE cancel, DWORD deadlineMilliseconds,
	const FileSharingRetryPolicy& retryPolicy)
{
	DWORD error = ERROR_SUCCESS;
	winutil::UniqueHandle file = openFileWithSharingRetry(
		path.c_str(), GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, error,
		cancel, deadlineMilliseconds, retryPolicy);
	if (!file)
	{
		LogFStatic(L"Error while reading configuration file %s: %s", path.c_str(), win32::errorMessage(error).c_str());
		ReadResult result;
		result.stream.setstate(std::ios::badbit);
		result.openError = error;
		return result;
	}

	return readOpened(file.get(), path, windowsAccess);
}

bool ConfigurationFileReader::readBytes(const JudgedPath& path, std::string& bytes)
{
	return readBytesHandle(path.leaf(), bytes);
}

ConfigurationFileReader::ReadResult ConfigurationFileReader::read(const JudgedPath& path)
{
	return readOpened(path.leaf(), path.path(), windowsAccess);
}

ConfigFileReference::Target ConfigurationFileReader::judgeWithRetry(const std::wstring& configPath,
	const std::wstring& written, HANDLE cancel, DWORD deadlineMilliseconds)
{
	const ULONGLONG start = GetTickCount64();
	DWORD backoff = 1;
	for (;;)
	{
		auto target = ConfigFileReference::target(configPath, written);
		const bool opened = static_cast<bool>(target);
		refuseOversized(target, windowsAccess);
		if (opened && !target.refusal.empty())
			return target;
		const ULONGLONG elapsed = GetTickCount64() - start;
		if (target.error != ERROR_SHARING_VIOLATION || elapsed >= deadlineMilliseconds)
			return target;
		const DWORD wait = static_cast<DWORD>((std::min)(ULONGLONG(backoff), deadlineMilliseconds - elapsed));
		if (cancel != nullptr)
		{
			if (WaitForSingleObject(cancel, wait) == WAIT_OBJECT_0)
				return target;
		}
		else
			Sleep(wait);
		backoff = (std::min)(backoff * 2, 20UL);
	}
}
