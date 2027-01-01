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

// A line of the configuration the engine had something to say about: the
// file it is in, its 1-based number, and the engine's reason.
struct ConfigLineNote
{
	std::wstring file;
	int line = 0;
	std::wstring text;
	std::wstring statement; // the line as the engine read it, trimmed; empty when unknown
};

struct SessionRequest
{
	EngineSetup setup{EngineHost::Benchmark};
	unsigned bufferFrames = 0;
	double seconds = 30.0;
	std::vector<float> input;
	std::function<bool(const SessionProgress&)> progress;
	std::span<const ConfigCommand> commands = config::configCommands();
};

struct SessionResult
{
	bool loaded = false;
	std::wstring loadError;
	// When a line refused to set up: which one. line is 0 when the failure
	// is not a line's (the file itself could not be read).
	ConfigLineNote loadFailure;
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
	// Lines the engine recognised and could not read (a Convolution whose
	// file is missing, a Send, a mistyped parameter). Playback leaves them out
	// too, so the run measured the rest.
	std::vector<ConfigLineNote> skippedLines;
};

// "reason (line 4 of config.txt)".
std::wstring describeLine(const ConfigLineNote& note);

// Says why the root configuration file cannot be read, or returns an empty string.
// The engine itself treats a missing root file as an empty configuration.
std::wstring configurationReadError(const std::wstring& path);

// Loads one configuration and measures whole, real-time-paced device buffers on
// the calling thread. Progress callbacks also run on that thread.
SessionResult runSession(const SessionRequest& request);
}
