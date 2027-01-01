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
	unsigned long long scratchByteLimit = 0; // tests: the scratch and the output behave as a disk with this many bytes free in total; 0 = the real disk
	std::span<const ConfigCommand> commands = config::configCommands();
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
	// As SessionResult::skippedLines: the response is of the rest.
	std::vector<ConfigLineNote> skippedLines;
};

struct ImpulseSaveResult
{
	bool loaded = false;
	std::wstring loadError;
	bool stopped = false;
	unsigned sampleRate = 0;
	unsigned inputChannels = 0;
	unsigned outputChannels = 0;
	unsigned frames = 0;        // frames in the saved file
	unsigned fileChannels = 0;  // outputChannels, or inputChannels * outputChannels when mixing
	bool mixesChannels = false;
	bool reachedLimit = false;
	// More samples than Convolution reads (maximumPlayableSamples()). Nothing was saved.
	bool tooLong = false;
	// The disk ran short while measuring or saving. Nothing was saved and nothing is left behind.
	bool diskFull = false;
	// With diskFull: the bytes the save needs on the destination's volume at its largest
	// (scratch plus the unfinished file). 0 when unknown.
	unsigned long long requiredBytes = 0;
	// Another failure to write (access denied, bad path). Nothing is left behind.
	std::wstring writeError;
	bool saved = false;
	std::vector<ConfigLineNote> skippedLines;
};

// The most samples (frames times channels) Convolution and MultiConvolution
// read from one file. A longer response would not play.
unsigned long long maximumPlayableSamples();

// Measures one fresh engine per input channel. The callback and all engine work
// run on the calling thread. Holds the whole response in memory for tests and small uses.
ImpulseResult measureImpulseResponse(const ImpulseRequest& request);

// Measures like measureImpulseResponse and saves the response as a 32-bit float WAV at wavPath.
// Memory stays at a few buffers whatever the length: each input's answer goes to a scratch file
// beside wavPath while it is rendered, and the WAV is assembled from it.
// The scratch and the unfinished WAV get names of their own ("<wavPath>.<8 hex
// digits>.measuring" and ".saving"), so no other file is deleted or overwritten on the way;
// only the finished WAV replaces what was at wavPath. A wavPath that is the configuration
// itself, or a folder, is refused with writeError before anything is written.
ImpulseSaveResult saveImpulseResponse(const ImpulseRequest& request, const std::wstring& wavPath);

std::vector<float> straightResponse(const ImpulseResult& result);

std::wstring reproductionLines(const ImpulseResult& result, const std::wstring& fileName,
	const std::vector<std::wstring>& channelNames);
std::wstring reproductionLines(const ImpulseSaveResult& result, const std::wstring& fileName,
	const std::vector<std::wstring>& channelNames);

bool writeFloatWav(const std::wstring& path, const float* interleaved, unsigned frames,
	unsigned channels, unsigned sampleRate, std::wstring& error);
}
