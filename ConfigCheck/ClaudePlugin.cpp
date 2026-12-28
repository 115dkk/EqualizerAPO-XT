/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ClaudePlugin.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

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
	// Two sessions may start at the same time. Each writes a file of its own and
	// puts it in place whole, and both write the same.
	fs::path unfinished = path;
	unfinished += L".new-" + std::to_wstring(GetCurrentProcessId());
	{
		std::ofstream stream(unfinished, std::ios::binary | std::ios::trunc);
		stream.write(content.data(), static_cast<std::streamsize>(content.size()));
		stream.close();
		if (stream.fail())
			fail("could not write", unfinished);
	}
	fs::rename(unfinished, path, error);
	if (error)
	{
		std::error_code ignored;
		fs::remove(unfinished, ignored);
		if (readFileBytes(path.wstring()) != std::optional<std::string>(content))
			fail("could not write", path);
	}
}

// The files this program wrote into the folder, so that a later version removes
// the ones it no longer has and nothing else.
constexpr const wchar_t* listName = L"written-by-configcheck.txt";

void removeOutdated(const fs::path& target, const std::set<std::string>& kept)
{
	std::istringstream list(readFileBytes((target / listName).wstring()).value_or(std::string()));
	std::string line;
	while (std::getline(list, line))
	{
		if (line.ends_with('\r'))
			line.pop_back();
		const fs::path relative(text::fromUtf8(line));
		const bool inside = !line.empty() && relative.is_relative() && !relative.has_root_name()
			&& std::none_of(relative.begin(), relative.end(), [](const fs::path& part) { return part == L".."; });
		std::error_code ignored;
		if (inside && !kept.contains(line))
			fs::remove(target / relative, ignored);
	}
}
}

void writeClaudePlugin(const std::wstring& templateFolder, const std::wstring& targetFolder,
	const std::wstring& program)
{
	const std::string path = text::toUtf8(program);
	const fs::path source(templateFolder);
	const fs::path target(targetFolder);
	std::set<std::string> kept;

	if (!source.is_absolute() || !target.is_absolute())
		fail("not an absolute path:", source.is_absolute() ? target : source);
	const DWORD attributes = GetFileAttributesW(target.c_str());
	if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
		fail("the plug-in folder is a link to another place:", target);
	std::error_code error;
	fs::recursive_directory_iterator entry(source, error);
	if (error)
		fail("could not read", source);
	for (const fs::recursive_directory_iterator end; entry != end; entry.increment(error))
	{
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
		kept.insert(text::toUtf8(relative.generic_wstring()));
	}
	// An iterator that fails stands at the end, as if it had seen everything.
	if (error)
		fail("could not read", source);
	if (kept.empty())
		fail("no plug-in files in", source);
	removeOutdated(target, kept);
	std::string list;
	for (const std::string& name : kept)
		list += name + "\n";
	writeWhenDifferent(target / listName, list);
}
}
