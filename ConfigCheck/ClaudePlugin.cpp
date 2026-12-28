/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ClaudePlugin.h"

#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "FolderSnapshot.h"
#include "SubwooferRouting/Json.h"
#include "text/WideString.h"
#include "version.h"

namespace eapo::configcheck
{
namespace
{
namespace fs = std::filesystem;

[[noreturn]] void fail(const char* what, const fs::path& path)
{
	throw std::runtime_error(std::string(what) + " " + text::toUtf8(path.wstring()));
}

void replaceAll(std::string& content, std::string_view marker, const std::string& value)
{
	size_t position = 0;
	while ((position = content.find(marker, position)) != std::string::npos)
	{
		content.replace(position, marker.size(), value);
		position += value.size();
	}
}

// The inside of a JSON string, without its quotes.
std::string escapedForJson(const std::string& value)
{
	const std::string quoted = subroute::serializeJson(subroute::Json(value)).text.value_or("\"\"");
	return quoted.substr(1, quoted.size() - 2);
}

void writeWhenDifferent(const fs::path& path, const std::string& content)
{
	if (readFileBytes(path.wstring()) == std::optional<std::string>(content))
		return;
	std::error_code error;
	fs::create_directories(path.parent_path(), error);
	// Two sessions may start at the same time, so nobody sees half a file.
	fs::path unfinished = path;
	unfinished += L".new";
	{
		std::ofstream stream(unfinished, std::ios::binary | std::ios::trunc);
		stream.write(content.data(), static_cast<std::streamsize>(content.size()));
		stream.close();
		if (stream.fail())
			fail("could not write", unfinished);
	}
	fs::rename(unfinished, path, error);
	if (error && readFileBytes(path.wstring()) != std::optional<std::string>(content))
		fail("could not write", path);
}

void removeOthers(const fs::path& folder, const std::set<fs::path>& kept)
{
	std::error_code error;
	std::set<fs::path> stale;
	for (fs::recursive_directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error))
	{
		std::error_code ignored;
		if (entry->is_regular_file(ignored) && !kept.contains(entry->path().lexically_relative(folder)))
			stale.insert(entry->path());
	}
	for (const fs::path& path : stale)
		fs::remove(path, error);
}
}

void writeClaudePlugin(const std::wstring& templateFolder, const std::wstring& targetFolder,
	const std::wstring& program)
{
	const std::string path = text::toUtf8(program);
	const fs::path source(templateFolder);
	const fs::path target(targetFolder);
	std::set<fs::path> kept;

	std::error_code error;
	fs::recursive_directory_iterator entry(source, error);
	if (error)
		fail("could not read", source);
	for (const fs::recursive_directory_iterator end; entry != end; entry.increment(error))
	{
		if (error)
			fail("could not read", source);
		if (!entry->is_regular_file())
			continue;
		std::optional<std::string> content = readFileBytes(entry->path().wstring());
		if (!content)
			fail("could not read", entry->path());
		// A Windows checkout gives the template Windows line ends. The files are
		// for a program that reads front matter by its lines, so they are the
		// same wherever they were built.
		replaceAll(*content, "\r\n", "\n");
		const bool json = entry->path().extension() == L".json";
		replaceAll(*content, "@CONFIG_CHECK@", json ? escapedForJson(path) : path);
		replaceAll(*content, "@VERSION@", eapoDisplayVersion());
		fs::path relative = entry->path().lexically_relative(source);
		// Kept under a plain name until here: archives and artifact uploads
		// leave out names that begin with a point.
		if (relative == fs::path("plugin.json"))
			relative = fs::path(".claude-plugin") / relative;
		writeWhenDifferent(target / relative, *content);
		kept.insert(relative);
	}
	if (kept.empty())
		fail("no plug-in files in", source);
	removeOthers(target, kept);
}
}
