/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "PluginFile.h"

#include <string>
#include <vector>

namespace eapo::vst::isolated
{
struct PluginEntry
{
	std::string name;
	std::string path;
	bool vst3 = false;
	PluginRuntime runtime = PluginRuntime::Unknown;
};
enum class PluginFolderKind { Elf, Windows };
enum class InstallProblem
{
	None,
	Unreadable,
	NotAModule,
	WrongMachine,
	NotAPlugin,
	GlibcNotSupported,
	WindowsNotSupported,
	TooLarge,
	FolderNotWritable,
	NameTaken,
	BadSource
};
struct InstallOptions { bool glibc = false; };
struct InstallResult { InstallProblem problem = InstallProblem::None; PluginEntry entry; };
// Control-thread API; serialize calls. Never throws. Paths are absolute because
// the engine's POSIX default plug-in directory is empty.
class PluginFolder
{
public:
	explicit PluginFolder(std::string directory, PluginFolderKind kind = PluginFolderKind::Elf);
	std::vector<PluginEntry> entries() const;
	InstallResult install(const std::string& staged, const std::string& displayName,
		PluginFormat format = PluginFormat::None, InstallOptions options = {});
	bool remove(const std::string& entryPath);
	std::string stagingDirectory() const;
	static std::string safeName(const std::string& displayName);
private:
	std::string directory;
	PluginFolderKind kind = PluginFolderKind::Elf;
};
}
