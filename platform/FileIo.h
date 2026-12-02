/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "platform/FileHandle.h"

#ifdef _WIN32
#include "platform/PlatformTypes.h"
#else
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace platform
{
inline std::int64_t fileSize(FileHandle file) noexcept
{
#ifdef _WIN32
	LARGE_INTEGER size{};
	return file != invalidFileHandle && GetFileSizeEx(file, &size) ? size.QuadPart : -1;
#else
	struct stat info{};
	return file != invalidFileHandle && fstat(file, &info) == 0 ? info.st_size : -1;
#endif
}

inline std::int64_t seekFile(FileHandle file, std::int64_t offset, int whence) noexcept
{
#ifdef _WIN32
	const DWORD method = whence == SEEK_SET ? FILE_BEGIN : whence == SEEK_CUR ? FILE_CURRENT : FILE_END;
	LARGE_INTEGER distance{}, position{};
	distance.QuadPart = offset;
	return SetFilePointerEx(file, distance, &position, method) ? position.QuadPart : -1;
#else
	return lseek(file, static_cast<off_t>(offset), whence);
#endif
}

inline std::size_t readFile(FileHandle file, void* data, std::size_t count) noexcept
{
#ifdef _WIN32
	DWORD received = 0;
	const DWORD request = static_cast<DWORD>((std::min)(count, static_cast<std::size_t>(MAXDWORD)));
	return ReadFile(file, data, request, &received, nullptr) ? received : 0;
#else
	for (;;)
	{
		const ssize_t received = read(file, data, count);
		if (received < 0 && errno == EINTR) continue;
		return received > 0 ? static_cast<std::size_t>(received) : 0;
	}
#endif
}

inline bool readFileAt(FileHandle file, std::uint64_t offset, void* data, std::size_t count) noexcept
{
#ifdef _WIN32
	if (offset > static_cast<std::uint64_t>((std::numeric_limits<LONGLONG>::max)())) return false;
	LARGE_INTEGER position{};
	position.QuadPart = static_cast<LONGLONG>(offset);
	if (!SetFilePointerEx(file, position, nullptr, FILE_BEGIN)) return false;
	return readFile(file, data, count) == count;
#else
	std::size_t done = 0;
	while (done < count)
	{
		const ssize_t received = pread(file, static_cast<char*>(data) + done, count - done,
			static_cast<off_t>(offset + done));
		if (received < 0 && errno == EINTR) continue;
		if (received <= 0) return false;
		done += static_cast<std::size_t>(received);
	}
	return true;
#endif
}

inline std::uint64_t modificationTime(FileHandle file) noexcept
{
#ifdef _WIN32
	FILE_BASIC_INFO attributes{};
	return GetFileInformationByHandleEx(file, FileBasicInfo, &attributes, sizeof(attributes))
		? static_cast<std::uint64_t>(attributes.LastWriteTime.QuadPart) : 0;
#else
	struct stat info{};
	if (fstat(file, &info) != 0) return 0;
	return static_cast<std::uint64_t>(info.st_mtim.tv_sec) * 1000000000ull
		+ static_cast<std::uint64_t>(info.st_mtim.tv_nsec);
#endif
}
}
