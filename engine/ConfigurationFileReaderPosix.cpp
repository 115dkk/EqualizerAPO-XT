/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "engine/ConfigurationFileReader.h"

#include <cerrno>
#include <cstdint>
#include <sys/stat.h>
#include <utility>
#include <unistd.h>

#include "services/security/ConfigPathPolicy.h"
#include "services/logging/Logging.h"

namespace
{
bool sizeOf(platform::FileHandle file, uint64_t& bytes)
{
	struct stat info{};
	if (file == platform::invalidFileHandle || fstat(file, &info) != 0 || info.st_size < 0)
		return false;
	bytes = static_cast<uint64_t>(info.st_size);
	return true;
}

bool readFile(platform::FileHandle file, std::string& bytes)
{
	uint64_t length = 0;
	if (!sizeOf(file, length))
		return false;
	if (length > configfile::kMaximumConfigurationBytes)
	{
		errno = EFBIG;
		return false;
	}
	bytes.resize(static_cast<size_t>(length));
	size_t offset = 0;
	while (offset < bytes.size())
	{
		const ssize_t count = pread(file, bytes.data() + offset, bytes.size() - offset,
			static_cast<off_t>(offset));
		if (count < 0 && errno == EINTR)
			continue;
		if (count == 0)
			errno = EIO;
		if (count <= 0)
			return false;
		offset += static_cast<size_t>(count);
	}
	return true;
}

const configfile::OpenedFileAccess posixAccess = {
	sizeOf,
	readFile,
	[]() -> DWORD { return static_cast<DWORD>(errno != 0 ? errno : EIO); },
	[](DWORD error) -> std::wstring { return L"errno " + std::to_wstring(error); },
	static_cast<DWORD>(EFBIG),
	static_cast<DWORD>(EIO),
};

ConfigurationFileReader::ReadResult readJudged(const JudgedPath& path)
{
	return ConfigurationFileReader::readOpened(path.leaf(), path.path(), posixAccess);
}
}

std::stringstream ConfigurationFileReader::readWithRetry(const std::wstring& path, HANDLE cancel,
	DWORD deadlineMilliseconds)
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
	const std::wstring& path, HANDLE, DWORD)
{
	auto target = ConfigPathPolicy::judge(path, path);
	if (target)
		return readJudged(target.path);
	ReadResult result;
	result.stream.setstate(std::ios::badbit);
	result.openError = target.error;
	return result;
}

ConfigurationFileReader::ReadResult ConfigurationFileReader::readWithRetryResult(
	const std::wstring& path, HANDLE cancel, DWORD deadlineMilliseconds,
	const FileSharingRetryPolicy&)
{
	return readWithRetryResult(path, cancel, deadlineMilliseconds);
}

bool ConfigurationFileReader::readBytes(const JudgedPath& path, std::string& bytes)
{
	return readFile(path.leaf(), bytes);
}

std::stringstream ConfigurationFileReader::read(const JudgedPath& path)
{
	return readJudged(path).stream;
}

ConfigFileReference::Target ConfigurationFileReader::judgeWithRetry(const std::wstring& configPath,
	const std::wstring& written, HANDLE, DWORD)
{
	auto target = ConfigFileReference::target(configPath, written);
	refuseOversized(target, posixAccess);
	return target;
}
