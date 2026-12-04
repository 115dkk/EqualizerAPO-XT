/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "GuestPath.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>

#include "text/WideString.h"
#include "vst/winehost/Runtime.h"

namespace eapo::vst::winehost
{
std::string guestLibraryPath(const Locations& locations, const std::wstring& libraryPath)
{
	const std::string drive = std::filesystem::canonical(locations.payload + "/wine-prefix/drive_c").string();
	const std::filesystem::path written = text::toUtf8(libraryPath);
	const std::string path = (std::filesystem::canonical(written.parent_path()) / written.filename()).string();
	const auto resolved = std::filesystem::canonical(written);
	if (!path.starts_with(drive + "/"))
		throw std::runtime_error("library name is outside the Wine C drive");
	if (!resolved.string().starts_with(locations.payload + "/") || !std::filesystem::is_regular_file(resolved))
		throw std::runtime_error("library target is not a regular file inside the payload");
	std::string guest = "C:\\" + path.substr(drive.size() + 1);
	std::replace(guest.begin(), guest.end(), '/', '\\');
	if (guest.find_first_of("\"\r\n") != std::string::npos)
		throw std::runtime_error("library path is not a single Wine command token");
	return guest;
}
}
