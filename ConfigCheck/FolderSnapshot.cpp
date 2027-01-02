/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "FolderSnapshot.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>

#include "engine/ConfigurationFileReader.h"
#include "text/WideString.h"

namespace eapo::configcheck
{
namespace
{
namespace fs = std::filesystem;

constexpr uintmax_t largestFile = 1024 * 1024;
constexpr size_t largestTotal = 16 * 1024 * 1024;
constexpr size_t mostEntries = 20000;
constexpr std::string_view signature = "EAPO snapshot 1\n";
constexpr auto leftoverAge = std::chrono::hours(24);

bool isTextFile(const fs::path& path)
{
	return text::toLower(path.extension().wstring()) == L".txt";
}

void appendSized(std::string& output, const std::string& bytes)
{
	output += std::to_string(bytes.size());
	output += '\n';
	output += bytes;
}

std::optional<std::string> readSized(std::string_view& input)
{
	const size_t end = input.find('\n');
	if (end == 0 || end == std::string_view::npos || end > 12)
		return std::nullopt;
	size_t size = 0;
	for (const char digit : input.substr(0, end))
	{
		if (digit < '0' || digit > '9')
			return std::nullopt;
		size = size * 10 + static_cast<size_t>(digit - '0');
	}
	input.remove_prefix(end + 1);
	if (size > input.size())
		return std::nullopt;
	std::string bytes(input.substr(0, size));
	input.remove_prefix(size);
	return bytes;
}

void removeLeftovers(const fs::path& folder)
{
	std::error_code error;
	const auto now = fs::file_time_type::clock::now();
	for (fs::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error))
	{
		std::error_code ignored;
		const auto written = entry->last_write_time(ignored);
		if (!ignored && entry->path().extension() == L".snapshot" && now - written > leftoverAge)
			fs::remove(entry->path(), ignored);
	}
}

fs::path snapshotPath(const std::wstring& folder, const std::wstring& name)
{
	return fs::path(folder) / (name + L".snapshot");
}
}

std::optional<std::string> readFileBytes(const std::wstring& path)
{
	std::error_code error;
	const uintmax_t size = fs::file_size(path, error);
	if (error || size > configfile::kMaximumConfigurationBytes)
		return std::nullopt;
	std::ifstream stream(fs::path(path), std::ios::binary);
	if (!stream)
		return std::nullopt;
	std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	if (stream.bad() || bytes.size() != size)
		return std::nullopt;
	return bytes;
}

FolderSnapshot FolderSnapshot::take(const std::wstring& folder)
{
	FolderSnapshot snapshot;
	std::error_code error;
	size_t entries = 0;
	size_t total = 0;
	fs::recursive_directory_iterator entry(folder, error);
	for (const fs::recursive_directory_iterator end; !error && entry != end; entry.increment(error))
	{
		if (++entries > mostEntries)
		{
			snapshot.allRead = false;
			break;
		}
		if (!isTextFile(entry->path()))
			continue;
		std::error_code statusError;
		if (!entry->is_regular_file(statusError))
		{
			if (statusError)
				snapshot.allRead = false;
			continue;
		}
		if (entry->file_size(statusError) > largestFile || statusError)
		{
			snapshot.allRead = false;
			continue;
		}
		std::optional<std::string> bytes = readFileBytes(entry->path().wstring());
		if (!bytes || bytes->size() > largestFile)
		{
			snapshot.allRead = false;
			continue;
		}
		total += bytes->size();
		if (total > largestTotal)
		{
			snapshot.allRead = false;
			break;
		}
		snapshot.contents.emplace(entry->path().wstring(), std::move(*bytes));
	}
	if (error)
		snapshot.allRead = false;
	return snapshot;
}

bool FolderSnapshot::keep(const std::wstring& folder, const std::wstring& name) const
{
	std::error_code error;
	fs::create_directories(folder, error);
	removeLeftovers(folder);

	std::string output(signature);
	for (const auto& [path, bytes] : contents)
	{
		appendSized(output, text::toUtf8(path));
		appendSized(output, bytes);
	}
	std::ofstream stream(snapshotPath(folder, name), std::ios::binary | std::ios::trunc);
	stream.write(output.data(), static_cast<std::streamsize>(output.size()));
	stream.close();
	return !stream.fail();
}

std::optional<FolderSnapshot> FolderSnapshot::takeBack(const std::wstring& folder, const std::wstring& name)
{
	const fs::path path = snapshotPath(folder, name);
	const std::optional<std::string> bytes = readFileBytes(path.wstring());
	std::error_code ignored;
	fs::remove(path, ignored);
	if (!bytes || !bytes->starts_with(signature))
		return std::nullopt;

	FolderSnapshot snapshot;
	std::string_view rest(*bytes);
	rest.remove_prefix(signature.size());
	while (!rest.empty())
	{
		const std::optional<std::string> name8 = readSized(rest);
		std::optional<std::string> content = name8 ? readSized(rest) : std::nullopt;
		if (!content)
			return std::nullopt;
		snapshot.contents.emplace(text::fromUtf8(*name8), std::move(*content));
	}
	return snapshot;
}
}
