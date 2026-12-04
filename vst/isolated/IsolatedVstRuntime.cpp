/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "IsolatedVstRuntime.h"

#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <utility>

namespace eapo::vst::isolated
{
namespace
{
std::mutex locationsMutex;
std::optional<RuntimeLocations> configuredLocations;

// The callers pass std::getenv("NAME") with the name written out, which is
// the form Test-SourceSync.ps1 matches against docs/EnvironmentVariables.md.
std::string orEmpty(const char* value)
{
	return value ? value : "";
}
}

bool RuntimeLocations::valid() const
{
	const bool noGlibc = glibcLoader.empty() && glibcLibraryDirectory.empty() && glibcWorker.empty();
	const bool completeGlibc = !glibcLoader.empty() && !glibcLibraryDirectory.empty() && !glibcWorker.empty();
	return !worker.empty() && (noGlibc || completeGlibc);
}

void setRuntimeLocations(RuntimeLocations locations)
{
	const std::lock_guard<std::mutex> lock(locationsMutex);
	configuredLocations = std::move(locations);
}

std::optional<RuntimeLocations> runtimeLocations()
{
	const std::lock_guard<std::mutex> lock(locationsMutex);
	RuntimeLocations locations = configuredLocations ? *configuredLocations : RuntimeLocations{
		orEmpty(std::getenv("EAPO_XT_VST_WORKER")), orEmpty(std::getenv("EAPO_XT_VST_GLIBC_LOADER")),
		orEmpty(std::getenv("EAPO_XT_VST_GLIBC_LIBRARY_DIR")), orEmpty(std::getenv("EAPO_XT_VST_GLIBC_WORKER"))};
	if (locations.worker.empty())
		return std::nullopt;
	std::error_code error;
	if (locations.glibcWorker.empty() || !std::filesystem::is_regular_file(locations.glibcWorker, error))
	{
		locations.glibcLoader.clear();
		locations.glibcLibraryDirectory.clear();
		locations.glibcWorker.clear();
	}
	return locations;
}
}
