/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The text files of the configuration folder at one moment, kept on disk
	between two runs of the hook: one before a shell command and one after it.
*/

#pragma once

#include <map>
#include <optional>
#include <string>

namespace eapo::configcheck
{
class FolderSnapshot
{
public:
	// Reads every .txt file below folder. Links to other folders are not
	// followed, and files over a megabyte are left out: no configuration is
	// written by hand at that size.
	static FolderSnapshot take(const std::wstring& folder);

	// Keeps the snapshot as name in folder, which is created when missing, and
	// clears away the ones a crashed session left there more than a day ago.
	// False when it could not be written.
	bool keep(const std::wstring& folder, const std::wstring& name) const;
	// The snapshot kept under that name, which is removed. Empty when there is
	// none or it is damaged.
	static std::optional<FolderSnapshot> takeBack(const std::wstring& folder, const std::wstring& name);

	const std::map<std::wstring, std::string>& files() const {return contents;}

private:
	// Absolute path to bytes.
	std::map<std::wstring, std::string> contents;
};

// The bytes of a file, or nothing when it cannot be read.
std::optional<std::string> readFileBytes(const std::wstring& path);
}
