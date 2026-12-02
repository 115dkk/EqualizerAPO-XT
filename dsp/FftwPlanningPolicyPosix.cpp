/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "dsp/FftwPlanningPolicy.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <unordered_set>

#include <fftw3.h>

#include "services/logging/Logging.h"
#include "text/WideString.h"

namespace
{
std::mutex& plannerMutex() { static std::mutex value; return value; }
std::string& wisdomPath() { static std::string value; return value; }
std::unordered_set<int>& exportedLengths() { static std::unordered_set<int> value; return value; }

void initializeWisdom()
{
	static std::once_flag initialized;
	std::call_once(initialized, [] {
		const char* configured = std::getenv("EAPO_XT_FFTW_WISDOM_DIR");
		if (configured == nullptr || *configured == '\0') configured = std::getenv("LOCALAPPDATA");
		if (configured == nullptr || *configured == '\0') return;
		std::filesystem::path directory(configured);
		if (std::getenv("EAPO_XT_FFTW_WISDOM_DIR") == nullptr) directory /= "EqualizerAPO";
		std::error_code error;
		std::filesystem::create_directories(directory, error);
		if (error) return;
		wisdomPath() = (directory / "fftw_wisdom.dat").string();
		if (FILE* input = std::fopen(wisdomPath().c_str(), "rb"))
		{
			(void)fftw_import_wisdom_from_file(input);
			std::fclose(input);
		}
	});
}
}

void FftwPlanningPolicy::ensurePlannerThreadSafe()
{
	static std::once_flag installed;
	std::call_once(installed, [] { fftw_make_planner_thread_safe(); });
}

FftwPlanningPolicy::Session::Session()
	: plannerLock((ensurePlannerThreadSafe(), plannerMutex()))
{
	initializeWisdom();
}

unsigned FftwPlanningPolicy::Session::flags() const
{
	return FFTW_MEASURE | FFTW_PRESERVE_INPUT;
}

bool FftwPlanningPolicy::Session::exportWisdomForLength(int transformLength)
{
	if (wisdomPath().empty()) return false;
	if (exportedLengths().contains(transformLength)) return true;
	FILE* output = std::fopen(wisdomPath().c_str(), "wb");
	if (output == nullptr) return false;
	fftw_export_wisdom_to_file(output);
	const bool ok = std::ferror(output) == 0 && std::fclose(output) == 0;
	if (ok) exportedLengths().insert(transformLength);
	return ok;
}
