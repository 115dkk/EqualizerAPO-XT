/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <istream>
#include <iterator>
#include "services/security/ConfigFileReference.h"
#include "text/WideString.h"
#include "platform/PlatformTypes.h"
#ifdef _WIN32
#include "platform/windows/TextEncoding.h"
#endif
#include <sstream>
#include <string>
#include <utility>
#include <vector>

class FileSharingRetryPolicy;

namespace configfile
{
inline constexpr uint64_t kMaximumConfigurationBytes = 16ull * 1024 * 1024;

inline std::wstring configurationSizeProblem(const std::wstring& path, uint64_t bytes)
{
	return L"The configuration file \"" + path + L"\" is "
		+ std::to_wstring(bytes) + L" bytes; the limit is "
		+ std::to_wstring(kMaximumConfigurationBytes) + L" bytes";
}

// What reading an opened file needs from the platform: its size, its bytes
// and its last error, as a number and as log text. The Windows and POSIX
// readers each fill this once. The size limit, the two log sentences and the
// stream are written once, in ConfigurationFileReaderCommon.cpp, because a
// change to one reader was missed in the other (audit #669 C4).
struct OpenedFileAccess
{
	bool (*size)(platform::FileHandle file, uint64_t& bytes) = nullptr;
	// Fails with the platform's "too large" error over the limit.
	bool (*read)(platform::FileHandle file, std::string& bytes) = nullptr;
	DWORD (*lastError)() = nullptr;
	std::wstring (*describe)(DWORD error) = nullptr;
	DWORD tooLarge = 0;
	DWORD readFault = 0;
};
}

class ConfigurationFileReader
{
public:
	struct ReadResult
	{
		// A missing root is allowed, but a size refusal or read error after
		// opening aborts the load. Stream-only callers get a failed stream.
		std::stringstream stream;
		DWORD openError = ERROR_SUCCESS;
		DWORD readError = ERROR_SUCCESS;
	};

	// The part of a read that is the same on every platform: refuse a file
	// over the limit, read it, log a failure, return the stream.
	static ReadResult readOpened(platform::FileHandle file, const std::wstring& path,
		const configfile::OpenedFileAccess& access);
	// Marks an opened target over the limit as refused, with the sentence
	// readOpened logs.
	static void refuseOversized(ConfigFileReference::Target& target, const configfile::OpenedFileAccess& access);

	static bool readBytes(const JudgedPath& path, std::string& bytes);
	static std::stringstream read(const JudgedPath& path);
	static ConfigFileReference::Target judgeWithRetry(const std::wstring& configPath, const std::wstring& written,
		HANDLE cancel = nullptr, DWORD deadlineMilliseconds = 10000);
	static std::stringstream readWithRetry(
		const std::wstring& path, HANDLE cancel = nullptr, DWORD deadlineMilliseconds = 10000);
	static std::stringstream readWithRetry(const std::wstring& path, HANDLE cancel,
		DWORD deadlineMilliseconds, const FileSharingRetryPolicy& retryPolicy);
	static ReadResult readWithRetryResult(
		const std::wstring& path, HANDLE cancel = nullptr, DWORD deadlineMilliseconds = 10000);
	static ReadResult readWithRetryResult(const std::wstring& path, HANDLE cancel,
		DWORD deadlineMilliseconds, const FileSharingRetryPolicy& retryPolicy);

	static std::vector<std::wstring> decodeLines(std::istream& input)
	{
#ifdef _WIN32
		std::vector<std::wstring> lines;
		while (input.good())
		{
			std::string encodedLine;
			std::getline(input, encodedLine);
			if (!encodedLine.empty() && encodedLine.back() == '\r')
				encodedLine.pop_back();
			// Notepad's "UTF-8 with BOM" starts the file with EF BB BF. Kept, it decodes
			// to U+FEFF in front of the first key, which no factory then claims, so the
			// first command was dropped as prose without a report.
			if (lines.empty() && encodedLine.starts_with("\xEF\xBB\xBF"))
				encodedLine.erase(0, 3);

			std::wstring line = wintext::toWideString(encodedLine, CP_UTF8);
			if (line.find(L'\uFFFD') != std::wstring::npos)
				line = wintext::toWideString(encodedLine, CP_ACP);
			lines.push_back(std::move(line));
		}
		return lines;
#else
		std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
		return decodeLines(bytes);
#endif
	}

	static std::vector<std::wstring> decodeLines(const std::string& bytes)
	{
#ifdef _WIN32
		std::stringstream input;
		input.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		input.seekg(0);
		return decodeLines(input);
#else
		std::vector<std::wstring> lines;
		if (bytes.starts_with("\xFF\xFE"))
		{
			const std::wstring decoded = text::fromUtf16Le(bytes.substr(2));
			size_t start = 0;
			while (start <= decoded.size())
			{
				const size_t end = decoded.find(L'\n', start);
				std::wstring line = decoded.substr(start,
					end == std::wstring::npos ? std::wstring::npos : end - start);
				if (!line.empty() && line.back() == L'\r')
					line.pop_back();
				lines.push_back(std::move(line));
				if (end == std::wstring::npos)
					break;
				start = end + 1;
			}
			return lines;
		}

		size_t start = 0;
		while (start <= bytes.size())
		{
			const size_t end = bytes.find('\n', start);
			std::string encodedLine = bytes.substr(start,
				end == std::string::npos ? std::string::npos : end - start);
			if (!encodedLine.empty() && encodedLine.back() == '\r')
				encodedLine.pop_back();
			if (lines.empty() && encodedLine.starts_with("\xEF\xBB\xBF"))
				encodedLine.erase(0, 3);

			lines.push_back(text::fromUtf8(encodedLine));
			if (end == std::string::npos)
				break;
			start = end + 1;
		}
		return lines;
#endif
	}
};
