/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>
#include <functional>
#include <vector>

class FilterEngine;

namespace eapo::bench
{
// The figures Benchmark prints under "Batch timings". All in seconds.
// When count is zero, every figure is zero.
struct BatchStatistics
{
	size_t count = 0;
	double min = 0.0;
	double median = 0.0;
	double mean = 0.0;
	double p95 = 0.0;
	double p99 = 0.0;
	double max = 0.0;
};

BatchStatistics summarizeBatches(const std::vector<double>& batchSeconds);

// The loudest sample and the number of samples above full scale.
struct OutputLevel
{
	float peak = 0.0f;
	size_t samplesAboveFullScale = 0;
};

OutputLevel measureOutputLevel(const float* samples, size_t sampleCount);

// Fills an interleaved buffer with the same linear sine sweep on every channel.
void fillLinearSweep(std::vector<float>& interleaved, unsigned frameCount, unsigned channelCount,
	unsigned sampleRate, float fromHz, float toHz, float lengthSeconds);

struct TimedRunProgress
{
	size_t batchesDone = 0;
	size_t batchesTotal = 0;
	double lastBatchSeconds = 0.0;
};

struct TimedRunOptions
{
	unsigned batchSize = 0;
	unsigned repeatCount = 1;
	unsigned sampleRate = 0;
	bool realtime = false;
	// Called after every batch, outside the timed span, on the calling thread.
	// Returning false stops the run after that batch.
	std::function<bool(const TimedRunProgress&)> progress;
};

struct TimedRunResult
{
	std::vector<double> batchSeconds;
	std::vector<size_t> batchesOnProcessor;
	double wallSeconds = 0.0;
	double busySeconds = 0.0;
	bool mmcssFailed = false;
	unsigned long mmcssError = 0;
	bool stopped = false;
};

TimedRunResult runTimedBatches(FilterEngine& engine, const float* input, float* output,
	unsigned channelCount, unsigned timedFrameCount, const TimedRunOptions& options);

void renderTail(FilterEngine& engine, const float* input, float* output, unsigned channelCount,
	unsigned timedFrameCount, unsigned tailFrames, unsigned batchSize);
}
