/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "services/logging/Logging.h"

#include <cstdarg>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <mutex>
#include <utility>
#ifndef __ANDROID__
#include <vector>
#endif

#include "text/WideString.h"

std::atomic<bool> Logging::initialized{false};
std::wstring Logging::logPath;
std::atomic<bool> Logging::enableTrace{false};
FILE* Logging::presetFP = nullptr;
bool Logging::compact = false;
bool Logging::useConsoleColors = false;

namespace
{
std::mutex& logMutex()
{
	static std::mutex mutex;
	return mutex;
}

using OwnedLogFile = std::unique_ptr<FILE, decltype(&std::fclose)>;

OwnedLogFile& ownedLogFile()
{
	static OwnedLogFile file(nullptr, &std::fclose);
	return file;
}

std::wstring portableFormat(const wchar_t* format)
{
	std::wstring result;
	for (size_t index = 0; format[index] != L'\0'; ++index)
	{
		if (format[index] != L'%')
		{
			result.push_back(format[index]);
			continue;
		}
		result.push_back(L'%');
		if (format[index + 1] == L'%')
		{
			result.push_back(format[++index]);
			continue;
		}
		size_t cursor = index + 1;
		while (std::wcschr(L"-+ #0*.0123456789", format[cursor]) != nullptr)
			result.push_back(format[cursor++]);
		if (format[cursor] == L'I' && format[cursor + 1] == L'u')
		{
			result += L"zu";
			index = cursor + 1;
			continue;
		}
		if (format[cursor] == L's')
		{
			result += L"ls";
			index = cursor;
			continue;
		}
		if (format[cursor] == L'S')
		{
			result.push_back(L's');
			index = cursor;
			continue;
		}
		result.push_back(format[cursor]);
		index = cursor;
	}
	return result;
}

#ifndef __ANDROID__
std::wstring formatMessage(const std::wstring& format, va_list args)
{
	std::vector<wchar_t> buffer(1024);
	for (;;)
	{
		va_list copy;
		va_copy(copy, args);
		const int count = std::vswprintf(buffer.data(), buffer.size(), format.c_str(), copy);
		va_end(copy);
		if (count >= 0 && static_cast<size_t>(count) < buffer.size())
			return std::wstring(buffer.data(), static_cast<size_t>(count));
		if (buffer.size() >= 1024 * 1024)
			return std::wstring();
		buffer.resize(count >= 0 ? static_cast<size_t>(count) + 1 : buffer.size() * 2);
	}
}
#endif
}

void Logging::log(const char* file, int line, const void* caller, bool trace,
	const wchar_t* format, ...)
{
	if (trace && !enableTrace.load(std::memory_order_relaxed))
		return;
	std::lock_guard<std::mutex> lock(logMutex());
	FILE* output = presetFP != nullptr ? presetFP : stderr;
	const std::wstring normalized = portableFormat(format);
	va_list args;
	va_start(args, format);
#ifdef __ANDROID__
	if (!compact)
		std::fprintf(output, "%s:%d %p ", file, line, caller);
	if (trace)
		std::fputws(L"(TRACE) ", output);
	std::vfwprintf(output, normalized.c_str(), args);
	std::fputwc(L'\n', output);
#else
	// glibc fixes a stream's orientation at its first use and then refuses
	// the other kind of write, so the line follows what the stream already is.
	const bool wideStream = std::fwide(output, 0) >= 0;
	if (wideStream)
	{
		if (!compact)
			std::fwprintf(output, L"%hs:%d %p ", file, line, caller);
		if (trace)
			std::fputws(L"(TRACE) ", output);
		std::vfwprintf(output, normalized.c_str(), args);
		std::fputwc(L'\n', output);
	}
	else
	{
		if (!compact)
			std::fprintf(output, "%s:%d %p ", file, line, caller);
		if (trace)
			std::fputs("(TRACE) ", output);
		const std::string message = text::toUtf8(formatMessage(normalized, args));
		std::fwrite(message.data(), 1, message.size(), output);
		std::fputc('\n', output);
	}
#endif
	// Every branch above leaves args started.
	va_end(args);
	std::fflush(output);
	initialized.store(true, std::memory_order_release);
}

void Logging::useDefaultApoLog()
{
	useStream(stderr, false, false, false);
}

void Logging::useFile(const std::wstring& path, bool trace, bool compactValue, bool colors,
	const std::wstring& fallback)
{
	OwnedLogFile opened(std::fopen(text::toUtf8(path).c_str(), "ab"), &std::fclose);
	if (opened == nullptr && !fallback.empty())
		opened.reset(std::fopen(text::toUtf8(fallback).c_str(), "ab"));
	std::lock_guard<std::mutex> lock(logMutex());
	ownedLogFile() = std::move(opened);
	presetFP = ownedLogFile() != nullptr ? ownedLogFile().get() : stderr;
	enableTrace.store(trace, std::memory_order_relaxed);
	compact = compactValue;
	useConsoleColors = colors;
	logPath = path;
	initialized.store(true, std::memory_order_release);
}

bool Logging::useUserFile(const std::wstring& fileName, bool trace, bool compactValue, bool colors)
{
	const std::wstring directory = userLogDirectory();
	std::error_code error;
	std::filesystem::create_directories(text::toUtf8(directory), error);
	useFile(directory + L"/" + fileName, trace, compactValue, colors);
	return presetFP != stderr;
}

void Logging::useStream(FILE* fp, bool trace, bool compactValue, bool colors)
{
	set(fp, trace, compactValue, colors);
	logPath.clear();
}

void Logging::refreshTrace()
{
}

void Logging::set(FILE* fp, bool trace, bool compactValue, bool colors)
{
	std::lock_guard<std::mutex> lock(logMutex());
	if (fp != ownedLogFile().get())
		ownedLogFile().reset();
	presetFP = fp;
	enableTrace.store(trace, std::memory_order_relaxed);
	compact = compactValue;
	useConsoleColors = colors;
	initialized.store(true, std::memory_order_release);
}

std::wstring Logging::currentPath()
{
	std::lock_guard<std::mutex> lock(logMutex());
	return logPath;
}

std::wstring Logging::userLogDirectory()
{
	const char* base = std::getenv("EAPO_XT_LOG_DIR");
	if (base == nullptr)
		base = std::getenv("TMPDIR");
	return text::fromUtf8(base == nullptr ? "/data/local/tmp" : base);
}
