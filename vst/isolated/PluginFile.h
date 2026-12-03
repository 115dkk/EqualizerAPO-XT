/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <string>

namespace eapo::vst::isolated
{
enum class PluginFormat { None, Vst2, Vst3 };
enum class PluginRuntime { Unknown, Bionic, Glibc };
enum class PluginFileProblem { None, Unreadable, NotElf, WrongMachine, NotAPlugin };
struct PluginFileInfo
{
	PluginFileProblem problem = PluginFileProblem::Unreadable;
	bool vst2 = false;
	bool vst3 = false;
	PluginRuntime runtime = PluginRuntime::Unknown;
};
// Reads only ELF metadata. Never loads or executes the file. Never throws.
PluginFileInfo inspectPluginFile(const std::string& path);
}
