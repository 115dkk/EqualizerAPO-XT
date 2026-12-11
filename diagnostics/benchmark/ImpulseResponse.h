/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "diagnostics/benchmark/MeasurementSession.h"
#include "engine/FilterEngine.h"

namespace eapo::bench
{
struct ImpulseRequest
{
	EngineSetup setup{EngineHost::Benchmark};
	unsigned bufferFrames = 0;
	double maxSeconds = 10.0;
	std::function<bool(double)> progress;
};

struct ImpulseResult
{
	bool loaded = false;
	std::wstring loadError;
	bool stopped = false;
	unsigned sampleRate = 0;
	unsigned inputChannels = 0;
	unsigned outputChannels = 0;
	unsigned frames = 0;
	std::vector<float> matrix;
	bool mixesChannels = false;
	bool reachedLimit = false;
	// Nothing was measured: the device's channels times the limit is more
	// than the measurement can hold in memory. A lower limit fits.
	bool tooLarge = false;
	// As SessionResult::skippedLines: the response is of the rest.
	std::vector<ConfigLineNote> skippedLines;
};

// The most samples (frames times channels) Convolution and MultiConvolution
// read from one file. A longer response saves and then does not play.
unsigned long long maximumPlayableSamples();

// Measures one fresh engine per input channel. The callback and all engine work
// run on the calling thread.
ImpulseResult measureImpulseResponse(const ImpulseRequest& request);

std::vector<float> straightResponse(const ImpulseResult& result);

std::wstring reproductionLines(const ImpulseResult& result, const std::wstring& fileName,
	const std::vector<std::wstring>& channelNames);

bool writeFloatWav(const std::wstring& path, const float* interleaved, unsigned frames,
	unsigned channels, unsigned sampleRate, std::wstring& error);
}
