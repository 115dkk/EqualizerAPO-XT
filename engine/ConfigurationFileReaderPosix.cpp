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

ConfigurationFileReader::ReadResult readJudged(const JudgedPath& path)
{
	// The same sentence the Windows reader logs for a file over the limit.
	uint64_t length = 0;
	if (sizeOf(path.leaf(), length) && length > configfile::kMaximumConfigurationBytes)
	{
		LogFStatic(L"%ls", configfile::configurationSizeProblem(path.path(), length).c_str());
		return {failedStream(), ERROR_SUCCESS, static_cast<DWORD>(EFBIG)};
	}
	std::string bytes;
	if (!readFile(path.leaf(), bytes))
	{
		const int error = errno != 0 ? errno : EIO;
		LogFStatic(L"Error while reading configuration file %ls: errno %d", path.path().c_str(), error);
		return {failedStream(), ERROR_SUCCESS, static_cast<DWORD>(error)};
	}
	std::stringstream stream;
	stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
	stream.seekg(0);
	if (!stream.good())
		return {failedStream(), ERROR_SUCCESS, EIO};
	return {std::move(stream)};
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
	return {failedStream(), target.error};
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
	if (target)
	{
		uint64_t bytes = 0;
		if (sizeOf(target.path.leaf(), bytes) && bytes > configfile::kMaximumConfigurationBytes)
		{
			target.refusal = configfile::configurationSizeProblem(target.path.path(), bytes);
		}
	}
	return target;
}
