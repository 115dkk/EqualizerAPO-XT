/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <string>

namespace eapo::vst::winehost
{
struct Locations;

std::string guestLibraryPath(const Locations& locations, const std::wstring& libraryPath);
}
