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
namespace vstpath { inline std::wstring defaultPluginPath() { return L""; } }
#endif
