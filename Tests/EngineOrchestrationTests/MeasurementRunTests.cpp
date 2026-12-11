/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <cmath>
#include <numbers>
#include <numeric>
#include <string>
#include <vector>

#include "diagnostics/benchmark/MeasurementRun.h"
#include "EngineOrchestrationTestSupport.h"

namespace
{
constexpr unsigned sampleRate = 48000;
constexpr unsigned channelCount = 2;
constexpr unsigned batchSize = 480;

std::vector<float> measurementInput(unsigned frameCount)
{
	std::vector<float> input((size_t)frameCount * channelCount);
	for (size_t i = 0; i < input.size(); i++)
	{
		const int step = static_cast<int>(i % 17) - 8;
		input[i] = static_cast<float>(step) * 0.05f;
	}
	return input;
}

float minusSixDbGain()
{
	return static_cast<float>(std::pow(10.0, -6.0 / 20.0));
}
}

TEST_CASE(EngineOrchestrationTests, testMeasurementRunSummarizesBatches)
{
	const eapo::bench::BatchStatistics empty = eapo::bench::summarizeBatches({});
	harness.expectEqual(empty.count, size_t{0}, "an empty batch list has zero count");
	harness.expectEqual(empty.min, 0.0, "an empty batch list has zero minimum");
	harness.expectEqual(empty.median, 0.0, "an empty batch list has zero median");
	harness.expectEqual(empty.mean, 0.0, "an empty batch list has zero mean");
	harness.expectEqual(empty.p95, 0.0, "an empty batch list has zero p95");
	harness.expectEqual(empty.p99, 0.0, "an empty batch list has zero p99");
	harness.expectEqual(empty.max, 0.0, "an empty batch list has zero maximum");

	const std::vector<double> unsorted = {11.0, 1.0, 7.0, 3.0, 9.0, 5.0, 2.0, 10.0, 4.0, 8.0, 6.0};
	const eapo::bench::BatchStatistics statistics = eapo::bench::summarizeBatches(unsorted);
	harness.expectEqual(statistics.count, size_t{11}, "all known batch values are counted");
	harness.expectEqual(statistics.min, 1.0, "known minimum is exact");
	harness.expectEqual(statistics.median, 6.0, "known median is exact");
	harness.expectEqual(statistics.mean, 6.0, "known mean is exact");
	harness.expectEqual(statistics.p95, 10.0, "known p95 uses index nine");
	harness.expectEqual(statistics.p99, 10.0, "known p99 uses index nine");
	harness.expectEqual(statistics.max, 11.0, "known maximum is exact");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementRunMeasuresOutputLevel)
{
	const std::vector<float> samples = {-1.5f, -1.0f, -0.25f, 0.0f, 0.75f, 1.0f, 1.25f};
	const eapo::bench::OutputLevel level = eapo::bench::measureOutputLevel(samples.data(), samples.size());
	harness.expectEqual(level.peak, 1.5f, "the negative peak contributes its absolute level");
	harness.expectEqual(level.samplesAboveFullScale, size_t{2}, "only magnitudes above one are counted");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementRunFillsLinearSweep)
{
	constexpr unsigned frames = 6;
	constexpr unsigned channels = 3;
	constexpr unsigned rate = 8;
	constexpr float fromHz = 1.0f;
	constexpr float toHz = 3.0f;
	constexpr float seconds = 1.0f;
	std::vector<float> sweep;
	eapo::bench::fillLinearSweep(sweep, frames, channels, rate, fromHz, toHz, seconds);

	harness.requireEqual(sweep.size(), size_t{frames * channels}, "the sweep has frames times channels samples");
	for (unsigned frame = 0; frame < frames; frame++)
	{
		for (unsigned channel = 1; channel < channels; channel++)
		{
			harness.expectEqual(sweep[(size_t)frame * channels + channel], sweep[(size_t)frame * channels],
				"every channel in a sweep frame has the same value");
		}
	}
	harness.expectEqual(sweep[0], 0.0f, "the sweep starts at zero");
	for (const unsigned frame : {1u, 3u, 5u})
	{
		const double time = frame * 1.0 / rate;
		const float expected = static_cast<float>(std::sin(((fromHz + (toHz - fromHz)
			* (time / seconds) / 2) * time) * 2 * std::numbers::pi_v<double>));
		harness.expectEqual(sweep[(size_t)frame * channels], expected,
			"selected sweep frame equals the linear-sweep formula");
	}
}

TEST_CASE(EngineOrchestrationTests, testMeasurementRunProcessesRepeatedBatches)
{
	const std::wstring config = writeConfig(harness, L"measurement-run-batches.txt", "Preamp: -6 dB\n");
	FilterEngine engine;
	initializeEngine(engine, sampleRate, channelCount, batchSize, config);
	constexpr unsigned frameCount = batchSize * 10;
	const std::vector<float> input = measurementInput(frameCount);
	std::vector<float> output(input.size(), 0.0f);
	eapo::bench::TimedRunOptions options;
	options.batchSize = batchSize;
	options.repeatCount = 2;
	options.sampleRate = sampleRate;

	const eapo::bench::TimedRunResult result = eapo::bench::runTimedBatches(engine,
		input.data(), output.data(), channelCount, frameCount, options);
	harness.expectEqual(result.batchSeconds.size(), size_t{20}, "ten batches repeated twice produce twenty timings");
	harness.expectFalse(result.stopped, "a run without a progress callback completes");
	const float gain = minusSixDbGain();
	for (size_t i = (size_t)batchSize * channelCount; i < output.size(); i++)
		harness.expectNear(output[i], input[i] * gain, 1e-6, "settled preamp output has the requested gain");
	harness.requireEqual(result.batchesOnProcessor.size(), size_t{256}, "processor counts have 256 slots");
	const size_t processorBatches = std::accumulate(result.batchesOnProcessor.begin(),
		result.batchesOnProcessor.end(), size_t{0});
	harness.expectEqual(processorBatches, size_t{20}, "every processed batch contributes one processor count");
	harness.expectEqual(result.busySeconds, result.wallSeconds, "an unpaced run reports wall time as busy time");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementRunReportsProgressAndStops)
{
	const std::wstring config = writeConfig(harness, L"measurement-run-progress.txt", "Preamp: -6 dB\n");
	constexpr unsigned frameCount = batchSize * 10;
	const std::vector<float> input = measurementInput(frameCount);
	std::vector<float> output(input.size(), 0.0f);
	FilterEngine completeEngine;
	initializeEngine(completeEngine, sampleRate, channelCount, batchSize, config);
	std::vector<eapo::bench::TimedRunProgress> progressCalls;
	eapo::bench::TimedRunOptions options;
	options.batchSize = batchSize;
	options.repeatCount = 2;
	options.sampleRate = sampleRate;
	options.progress = [&](const eapo::bench::TimedRunProgress& progress) {
		progressCalls.push_back(progress);
		return true;
	};

	const eapo::bench::TimedRunResult complete = eapo::bench::runTimedBatches(completeEngine,
		input.data(), output.data(), channelCount, frameCount, options);
	harness.requireEqual(progressCalls.size(), size_t{20}, "progress is called once for every completed batch");
	for (size_t i = 0; i < progressCalls.size(); i++)
	{
		harness.expectEqual(progressCalls[i].batchesDone, i + 1, "progress counts completed batches from one");
		harness.expectEqual(progressCalls[i].batchesTotal, size_t{20}, "progress reports the full repeated batch count");
		harness.expectEqual(progressCalls[i].lastBatchSeconds, complete.batchSeconds[i],
			"progress reports the timing of the batch just completed");
	}
	harness.expectFalse(complete.stopped, "a callback that always continues does not stop the run");

	FilterEngine stoppedEngine;
	initializeEngine(stoppedEngine, sampleRate, channelCount, batchSize, config);
	output.assign(output.size(), 0.0f);
	options.progress = [](const eapo::bench::TimedRunProgress& progress) {
		return progress.batchesDone != 7;
	};
	const eapo::bench::TimedRunResult stopped = eapo::bench::runTimedBatches(stoppedEngine,
		input.data(), output.data(), channelCount, frameCount, options);
	harness.expectEqual(stopped.batchSeconds.size(), size_t{7}, "a false progress result stops after the seventh batch");
	harness.expectTrue(stopped.stopped, "a false progress result marks the run stopped");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementRunPacesBatchesOnTheAudioClock)
{
	const std::wstring config = writeConfig(harness, L"measurement-run-paced.txt", "Preamp: -6 dB\n");
	FilterEngine engine;
	initializeEngine(engine, sampleRate, channelCount, batchSize, config);
	constexpr unsigned frameCount = batchSize * 20;
	const std::vector<float> input = measurementInput(frameCount);
	std::vector<float> output(input.size(), 0.0f);
	eapo::bench::TimedRunOptions options;
	options.batchSize = batchSize;
	options.sampleRate = sampleRate;
	options.realtime = true;

	const eapo::bench::TimedRunResult result = eapo::bench::runTimedBatches(engine,
		input.data(), output.data(), channelCount, frameCount, options);
	harness.expectEqual(result.batchSeconds.size(), size_t{20}, "the paced run processes twenty batches");
	harness.expectTrue(result.wallSeconds >= 0.18, "twenty 10 ms batches take at least 180 ms when paced");
	const double measuredBusy = std::accumulate(result.batchSeconds.begin(), result.batchSeconds.end(), 0.0);
	harness.expectEqual(result.busySeconds, measuredBusy, "paced busy time is the sum of the batch timings");
	harness.expectTrue(result.busySeconds < result.wallSeconds, "paced busy time leaves out waits between batches");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementRunRendersPaddedTailWithoutWritingPastIt)
{
	const std::wstring config = writeConfig(harness, L"measurement-run-tail.txt", "Preamp: -6 dB\n");
	FilterEngine engine;
	initializeEngine(engine, sampleRate, channelCount, batchSize, config);
	constexpr unsigned timedFrames = batchSize;
	constexpr unsigned tailFrames = 100;
	constexpr float sentinel = 123.0f;
	std::vector<float> input((size_t)(timedFrames + batchSize) * channelCount, 0.0f);
	for (size_t i = (size_t)timedFrames * channelCount;
		i < (size_t)(timedFrames + tailFrames) * channelCount; i++)
	{
		input[i] = static_cast<float>(static_cast<int>(i % 11) - 5) * 0.04f;
	}
	std::vector<float> output(input.size(), sentinel);

	eapo::bench::renderTail(engine, input.data(), output.data(), channelCount,
		timedFrames, tailFrames, batchSize);
	const float gain = minusSixDbGain();
	for (size_t i = (size_t)timedFrames * channelCount;
		i < (size_t)(timedFrames + tailFrames) * channelCount; i++)
	{
		harness.expectNear(output[i], input[i] * gain, 1e-6, "the kept tail has the requested preamp gain");
	}
	for (size_t i = (size_t)(timedFrames + tailFrames) * channelCount; i < output.size(); i++)
		harness.expectEqual(output[i], sentinel, "rendering the tail does not write after the kept frames");
}
