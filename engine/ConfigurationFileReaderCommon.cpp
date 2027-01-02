/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "engine/ConfigurationFileReader.h"

#include "services/logging/Logging.h"

namespace
{
std::stringstream failedStream()
{
	std::stringstream stream;
	stream.setstate(std::ios::badbit);
	return stream;
}
}

std::stringstream ConfigurationFileReader::readWithRetry(
	const std::wstring& path, HANDLE cancel, DWORD deadlineMilliseconds)
{
	return readWithRetryResult(path, cancel, deadlineMilliseconds).stream;
}

std::stringstream ConfigurationFileReader::readWithRetry(const std::wstring& path, HANDLE cancel,
	DWORD deadlineMilliseconds, const FileSharingRetryPolicy& retryPolicy)
{
	return readWithRetryResult(path, cancel, deadlineMilliseconds, retryPolicy).stream;
}

ConfigurationFileReader::ReadResult ConfigurationFileReader::readOpened(platform::FileHandle file,
	const std::wstring& path, const configfile::OpenedFileAccess& access)
{
	uint64_t fileBytes = 0;
	if (access.size(file, fileBytes) && fileBytes > configfile::kMaximumConfigurationBytes)
	{
		auto problem = configfile::configurationSizeProblem(path, fileBytes);
		LogFStatic(L"%ls", problem.c_str());
		return {failedStream(), ERROR_SUCCESS, access.tooLarge, std::move(problem)};
	}

	auto failed = [&](DWORD error) -> ReadResult {
		auto problem = L"Error while reading configuration file " + path + L": " + access.describe(error);
		LogFStatic(L"%ls", problem.c_str());
		return {failedStream(), ERROR_SUCCESS, error, std::move(problem)};
	};
	std::string bytes;
	if (!access.read(file, bytes))
		return failed(access.lastError());

	std::stringstream stream;
	stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
	stream.seekg(0);
	if (!stream.good())
		return failed(access.readFault);
	return {std::move(stream)};
}

void ConfigurationFileReader::refuseOversized(ConfigFileReference::Target& target,
	const configfile::OpenedFileAccess& access)
{
	uint64_t fileBytes = 0;
	if (target && access.size(target.path.leaf(), fileBytes) && fileBytes > configfile::kMaximumConfigurationBytes)
		target.refusal = configfile::configurationSizeProblem(target.path.path(), fileBytes);
}
