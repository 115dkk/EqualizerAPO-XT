/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifndef _WIN32
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "platform/PlatformTypes.h"
#include "text/WideString.h"

#define sf_wchar_open(path, mode, info) sf_open(testNativePath(path).c_str(), mode, info)
inline constexpr DWORD MAX_PATH = 4096;
inline constexpr unsigned CP_ACP = 0;
inline constexpr unsigned CP_UTF8 = 65001;
inline constexpr DWORD ERROR_INVALID_FUNCTION = 1;
inline constexpr DWORD MOVEFILE_REPLACE_EXISTING = 1;
inline constexpr DWORD FILE_BEGIN = SEEK_SET;
using LONGLONG = long long;
inline constexpr DWORD INVALID_FILE_ATTRIBUTES = 0xffffffffu;
inline constexpr DWORD FILE_ATTRIBUTE_DIRECTORY = 0x10;
inline constexpr DWORD GENERIC_WRITE = 0x40000000;
inline constexpr DWORD FILE_SHARE_READ = 1;
inline constexpr DWORD CREATE_ALWAYS = 2;
inline constexpr DWORD FILE_ATTRIBUTE_NORMAL = 0x80;
inline constexpr int GetFileExInfoStandard = 0;
using BOOL = int;
inline constexpr int FALSE = 0;
inline constexpr int TRUE = 1;
inline constexpr DWORD GENERIC_READ = 0x80000000;
inline constexpr DWORD OPEN_EXISTING = 3;
#define INVALID_HANDLE_VALUE reinterpret_cast<HANDLE>(static_cast<intptr_t>(-1))

struct LARGE_INTEGER { long long QuadPart = 0; };
inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* value) { value->QuadPart = 1000000000ll; return TRUE; }
inline BOOL QueryPerformanceCounter(LARGE_INTEGER* value)
{
	value->QuadPart = std::chrono::duration_cast<std::chrono::nanoseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
	return TRUE;
}
inline ULONGLONG GetTickCount64()
{
	return static_cast<ULONGLONG>(std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count());
}
inline DWORD GetCurrentProcessId() { return static_cast<DWORD>(getpid()); }
inline DWORD GetCurrentThreadId()
{
	return static_cast<DWORD>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
}
inline void Sleep(DWORD milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }
struct WIN32_FILE_ATTRIBUTE_DATA
{
	DWORD dwFileAttributes = 0;
	DWORD nFileSizeHigh = 0;
	DWORD nFileSizeLow = 0;
};

inline std::string testNativePath(const std::wstring& path)
{
	std::string value = text::toUtf8(path);
	for (char& character : value) if (character == '\\') character = '/';
	return value;
}
inline DWORD GetFileAttributesW(const wchar_t* path)
{
	struct stat info{};
	if (stat(testNativePath(path).c_str(), &info) != 0) return INVALID_FILE_ATTRIBUTES;
	return S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}
inline int GetFileAttributesExW(const wchar_t* path, int, WIN32_FILE_ATTRIBUTE_DATA* output)
{
	struct stat info{};
	if (stat(testNativePath(path).c_str(), &info) != 0) return 0;
	output->dwFileAttributes = S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
	const uint64_t size = static_cast<uint64_t>(info.st_size);
	output->nFileSizeHigh = static_cast<DWORD>(size >> 32);
	output->nFileSizeLow = static_cast<DWORD>(size);
	return 1;
}
inline int _wcsicmp(const wchar_t* left, const wchar_t* right) { return wcscasecmp(left, right); }
inline int MultiByteToWideChar(unsigned, DWORD, const char* input, int inputLength,
	wchar_t* output, int capacity)
{
	const std::wstring converted = text::fromUtf8(std::string(input, static_cast<size_t>(inputLength)));
	if (output != nullptr && capacity >= static_cast<int>(converted.size()))
		std::copy(converted.begin(), converted.end(), output);
	return static_cast<int>(converted.size());
}
inline int WideCharToMultiByte(unsigned, DWORD, const wchar_t* input, int inputLength,
	char* output, int capacity, const char*, BOOL*)
{
	const std::string converted = text::toUtf8(std::wstring(input, static_cast<size_t>(inputLength)));
	if (output != nullptr && capacity >= static_cast<int>(converted.size()))
		std::copy(converted.begin(), converted.end(), output);
	return static_cast<int>(converted.size());
}
inline DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* output, DWORD capacity)
{
	const char* value = std::getenv(text::toUtf8(name).c_str());
	if (value == nullptr) return 0;
	const std::wstring wide = text::fromUtf8(value);
	if (output != nullptr && capacity > wide.size())
	{
		std::copy(wide.begin(), wide.end(), output);
		output[wide.size()] = 0;
	}
	return static_cast<DWORD>(wide.size());
}
inline int _wdupenv_s(wchar_t** output, size_t* count, const wchar_t* name)
{
	const char* value = std::getenv(text::toUtf8(name).c_str());
	if (value == nullptr) { *output = nullptr; if (count) *count = 0; return 0; }
	const std::wstring wide = text::fromUtf8(value);
	*output = static_cast<wchar_t*>(std::malloc((wide.size() + 1) * sizeof(wchar_t)));
	if (*output == nullptr) return 1;
	std::copy(wide.begin(), wide.end(), *output);
	(*output)[wide.size()] = 0;
	if (count) *count = wide.size() + 1;
	return 0;
}
inline int _wputenv_s(const wchar_t* name, const wchar_t* value)
{
	const std::string narrowName = text::toUtf8(name);
	const std::string narrowValue = text::toUtf8(value);
	return narrowValue.empty() ? unsetenv(narrowName.c_str())
		: setenv(narrowName.c_str(), narrowValue.c_str(), 1);
}
inline thread_local DWORD androidLastError = ERROR_SUCCESS;
inline DWORD GetLastError() { return androidLastError; }
inline int _wfopen_s(FILE** file, const wchar_t* path, const wchar_t* mode)
{
	*file = std::fopen(testNativePath(path).c_str(), text::toUtf8(mode).c_str());
	return *file == nullptr ? 1 : 0;
}
inline DWORD GetTempPathW(DWORD capacity, wchar_t* output)
{
	const char* temporary = std::getenv("TMPDIR");
	const std::wstring path = text::fromUtf8(temporary == nullptr ? "/data/local/tmp/" : temporary) + L"/";
	if (capacity <= path.size()) return static_cast<DWORD>(path.size() + 1);
	std::copy(path.begin(), path.end(), output);
	output[path.size()] = 0;
	return static_cast<DWORD>(path.size());
}
inline int tmpfile_s(FILE** file) { *file = std::tmpfile(); return *file == nullptr ? 1 : 0; }
inline int DeleteFileW(const wchar_t* path) { return std::remove(testNativePath(path).c_str()) == 0; }
inline int RemoveDirectoryW(const wchar_t* path) { return rmdir(testNativePath(path).c_str()) == 0; }
inline HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD, void*, DWORD creation, DWORD, void*)
{
	const char* mode = creation == CREATE_ALWAYS ? "wb" : (access & GENERIC_WRITE) ? "r+b" : "rb";
	FILE* file = std::fopen(testNativePath(path).c_str(), mode);
	return file == nullptr ? INVALID_HANDLE_VALUE : file;
}
inline int WriteFile(HANDLE file, const void* data, DWORD bytes, DWORD* written, void*)
{
	const size_t count = std::fwrite(data, 1, bytes, static_cast<FILE*>(file));
	if (written) *written = static_cast<DWORD>(count);
	return count == bytes;
}
inline int ReadFile(HANDLE file, void* data, DWORD bytes, DWORD* readBytes, void*)
{
	const size_t count = std::fread(data, 1, bytes, static_cast<FILE*>(file));
	if (readBytes) *readBytes = static_cast<DWORD>(count);
	return std::ferror(static_cast<FILE*>(file)) == 0;
}
inline int SetFilePointerEx(HANDLE file, LARGE_INTEGER distance, LARGE_INTEGER* position, DWORD method)
{
	if (std::fseek(static_cast<FILE*>(file), static_cast<long>(distance.QuadPart), static_cast<int>(method)) != 0) return 0;
	if (position) position->QuadPart = std::ftell(static_cast<FILE*>(file));
	return 1;
}
inline int SetEndOfFile(HANDLE file)
{
	return ftruncate(fileno(static_cast<FILE*>(file)), std::ftell(static_cast<FILE*>(file))) == 0;
}
inline int MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD)
{
	std::error_code error;
	std::filesystem::remove(testNativePath(to), error);
	error.clear();
	std::filesystem::rename(testNativePath(from), testNativePath(to), error);
	androidLastError = static_cast<DWORD>(error.value());
	return !error;
}
inline int GetFileSizeEx(HANDLE file, LARGE_INTEGER* size)
{
	const long position = std::ftell(static_cast<FILE*>(file));
	if (std::fseek(static_cast<FILE*>(file), 0, SEEK_END) != 0) return 0;
	size->QuadPart = std::ftell(static_cast<FILE*>(file));
	return std::fseek(static_cast<FILE*>(file), position, SEEK_SET) == 0;
}
inline int CloseHandle(HANDLE file) { return std::fclose(static_cast<FILE*>(file)) == 0; }
inline int CreateDirectoryW(const wchar_t* path, void*)
{
	std::error_code error;
	const bool created = std::filesystem::create_directory(testNativePath(path), error);
	androidLastError = created ? ERROR_SUCCESS : std::filesystem::is_directory(testNativePath(path))
		? ERROR_ALREADY_EXISTS : static_cast<DWORD>(error.value());
	return created;
}
inline DWORD GetFullPathNameW(const wchar_t* path, DWORD capacity, wchar_t* output, wchar_t**)
{
	std::error_code error;
	const std::wstring full = text::fromUtf8(std::filesystem::absolute(testNativePath(path), error).string());
	if (error) return 0;
	if (output != nullptr && capacity > full.size())
	{
		std::copy(full.begin(), full.end(), output);
		output[full.size()] = 0;
	}
	return static_cast<DWORD>(full.size());
}

struct WIN32_FIND_DATAW { wchar_t cFileName[MAX_PATH]{}; };
struct AndroidFindState
{
	std::vector<std::wstring> names;
	size_t index = 0;
};
inline void fillFindData(AndroidFindState* state, WIN32_FIND_DATAW* data)
{
	const std::wstring& name = state->names[state->index];
	const size_t count = (std::min)(name.size(), static_cast<size_t>(MAX_PATH - 1));
	std::copy_n(name.data(), count, data->cFileName);
	data->cFileName[count] = 0;
}
inline HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* data)
{
	std::filesystem::path value(testNativePath(pattern));
	const std::string extension = value.extension().string();
	auto* state = new AndroidFindState;
	std::error_code error;
	for (const auto& entry : std::filesystem::directory_iterator(value.parent_path(), error))
		if (extension == ".*" || value.filename() == "*" || entry.path().extension() == extension)
			state->names.push_back(text::fromUtf8(entry.path().filename().string()));
	if (state->names.empty()) { delete state; return INVALID_HANDLE_VALUE; }
	fillFindData(state, data);
	return state;
}
inline int FindNextFileW(HANDLE handle, WIN32_FIND_DATAW* data)
{
	auto* state = static_cast<AndroidFindState*>(handle);
	if (++state->index >= state->names.size()) return 0;
	fillFindData(state, data);
	return 1;
}
inline int FindClose(HANDLE handle) { delete static_cast<AndroidFindState*>(handle); return 1; }
#endif
