/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <istream>
#include "services/security/ConfigFileReference.h"
#include "text/WideString.h"
#include "platform/windows/TextEncoding.h"
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>


class FileSharingRetryPolicy;

class ConfigurationFileReader
{
public:
	struct ReadResult
	{
		// Only opening sets openError; a later read failure keeps the existing
		// failed-stream behavior for callers that do not distinguish root files.
		std::stringstream stream;
		DWORD openError = ERROR_SUCCESS;
	};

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
	}

	static std::vector<std::wstring> decodeLines(const std::string& bytes)
	{
		std::stringstream input;
		input.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		input.seekg(0);
		return decodeLines(input);
	}
};
