/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>

#ifdef _WIN32
#include "vst/VSTPluginLibrary.h"
namespace vstpath { inline std::wstring defaultPluginPath() { return VSTPluginLibrary::getDefaultPluginPath(); } }
#else
#include <cstdlib>
#include "text/WideString.h"
// The app sets the folder for its processing process (ProcessingPaths.kt).
// Without it a relative library name is taken from the working directory.
namespace vstpath
{
	inline std::wstring defaultPluginPath()
	{
		const char* folder = std::getenv("EAPO_XT_VST_PLUGIN_DIR");
		return folder != nullptr ? text::fromUtf8(folder) : std::wstring();
	}
}
#endif
