/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <istream>
#include <iterator>
#include "filters/ConfigFileReference.h"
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

class ConfigurationFileReader
{
public:
	static bool readBytes(const JudgedPath& path, std::string& bytes);
	static std::stringstream read(const JudgedPath& path);
	static ConfigFileReference::Target judgeWithRetry(const std::wstring& configPath, const std::wstring& written,
		HANDLE cancel = nullptr, DWORD deadlineMilliseconds = 10000);
	static std::stringstream readWithRetry(
		const std::wstring& path, HANDLE cancel = nullptr, DWORD deadlineMilliseconds = 10000);
	static std::stringstream readWithRetry(const std::wstring& path, HANDLE cancel,
		DWORD deadlineMilliseconds, const FileSharingRetryPolicy& retryPolicy);

	static std::vector<std::wstring> decodeLines(const std::string& bytes)
	{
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

			std::wstring line = text::fromUtf8(encodedLine);
#ifdef _WIN32
			// Keep the historical per-line fallback: one legacy ANSI line must not
			// reinterpret valid UTF-8 text elsewhere in the same configuration.
			if (line.find(L'\uFFFD') != std::wstring::npos)
				line = wintext::toWideString(encodedLine, CP_ACP);
#endif
			lines.push_back(std::move(line));
			if (end == std::string::npos)
				break;
			start = end + 1;
		}
		return lines;
	}

	static std::vector<std::wstring> decodeLines(std::istream& input)
	{
		std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
		return decodeLines(bytes);
	}
};
