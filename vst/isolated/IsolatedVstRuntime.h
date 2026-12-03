/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <optional>
#include <string>

namespace eapo::vst::isolated
{
struct RuntimeLocations
{
	std::string worker;
	std::string glibcLoader;
	std::string glibcLibraryDirectory;
	std::string glibcWorker;
	bool valid() const;
};

// Control thread only. Existing instances keep their worker configuration.
void setRuntimeLocations(RuntimeLocations locations);
std::optional<RuntimeLocations> runtimeLocations();
}
