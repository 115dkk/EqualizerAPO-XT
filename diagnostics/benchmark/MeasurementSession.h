/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "diagnostics/benchmark/MeasurementRun.h"
#include "diagnostics/benchmark/Verdict.h"
#include "engine/FilterEngine.h"

namespace eapo::bench
{
struct SessionProgress
{
	enum class Stage
	{
		Loading,
		Measuring
	};

	Stage stage = Stage::Loading;
	size_t batchesDone = 0;
	size_t batchesTotal = 0;
	double lastBatchSeconds = 0.0;
};

struct SessionRequest
{
	EngineSetup setup{EngineHost::Benchmark};
	unsigned bufferFrames = 0;
	double seconds = 30.0;
	std::vector<float> input;
	std::function<bool(const SessionProgress&)> progress;
};

struct SessionResult
{
	bool loaded = false;
	std::wstring loadError;
	double loadSeconds = 0.0;
	bool stopped = false;
	double limitSeconds = 0.0;
	TimedRunResult run;
	BatchStatistics statistics;
	size_t batchesOverLimit = 0;
	double coreLoad = 0.0;
	unsigned long long peakMemoryBytes = 0;
	unsigned latencyFrames = 0;
	std::vector<unsigned> latencyFramesByChannel;
	OutputLevel output;
	Verdict verdict;
};

// Says why the root configuration file cannot be read, or returns an empty string.
// The engine itself treats a missing root file as an empty configuration.
std::wstring configurationReadError(const std::wstring& path);

// Loads one configuration and measures whole, real-time-paced device buffers on
// the calling thread. Progress callbacks also run on that thread.
SessionResult runSession(const SessionRequest& request);
}
