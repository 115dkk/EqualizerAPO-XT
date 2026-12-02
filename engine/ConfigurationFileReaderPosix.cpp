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
constexpr uint64_t maximumConfigurationBytes = 16ull * 1024 * 1024;

std::stringstream failedStream()
{
	std::stringstream stream;
	stream.setstate(std::ios::badbit);
	return stream;
}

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
	if (!sizeOf(file, length) || length > maximumConfigurationBytes)
		return false;
	bytes.resize(static_cast<size_t>(length));
	size_t offset = 0;
	while (offset < bytes.size())
	{
		const ssize_t count = pread(file, bytes.data() + offset, bytes.size() - offset,
			static_cast<off_t>(offset));
		if (count < 0 && errno == EINTR)
			continue;
		if (count <= 0)
			return false;
		offset += static_cast<size_t>(count);
	}
	return true;
}

std::stringstream readJudged(const JudgedPath& path)
{
	std::string bytes;
	if (!readFile(path.leaf(), bytes))
	{
		LogFStatic(L"Error while reading configuration file %ls: errno %d", path.path().c_str(), errno);
		return failedStream();
	}
	std::stringstream stream;
	stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
	stream.seekg(0);
	return stream;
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
	ReadResult result;
	if (target)
		result.stream = readJudged(target.path);
	else
	{
		result.stream = failedStream();
		result.openError = target.error;
	}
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
	return readJudged(path);
}

ConfigFileReference::Target ConfigurationFileReader::judgeWithRetry(const std::wstring& configPath,
	const std::wstring& written, HANDLE, DWORD)
{
	auto target = ConfigFileReference::target(configPath, written);
	if (target)
	{
		uint64_t bytes = 0;
		if (sizeOf(target.path.leaf(), bytes) && bytes > maximumConfigurationBytes)
		{
			target.refusal = L"The configuration file \"" + target.path.path() + L"\" is "
				+ std::to_wstring(bytes) + L" bytes; the limit is "
				+ std::to_wstring(maximumConfigurationBytes) + L" bytes";
		}
	}
	return target;
}
