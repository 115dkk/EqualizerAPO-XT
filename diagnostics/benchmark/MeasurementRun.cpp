/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "diagnostics/benchmark/MeasurementRun.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

#include <avrt.h>

#include "diagnostics/performance/PrecisionTimer.h"
#include "engine/FilterEngine.h"
#include "platform/windows/Win32Resource.h"

namespace eapo::bench
{
namespace
{
struct MmcssTaskTraits : winutil::HandleTraits
{
	static void close(HANDLE task) noexcept { AvRevertMmThreadCharacteristics(task); }
};
}

BatchStatistics summarizeBatches(const std::vector<double>& batchSeconds)
{
	BatchStatistics statistics;
	statistics.count = batchSeconds.size();
	if (batchSeconds.empty())
		return statistics;

	std::vector<double> sorted = batchSeconds;
	std::sort(sorted.begin(), sorted.end());
	const auto pick = [&](double pct) {
		const size_t n = sorted.size();
		const size_t index = (size_t)(pct * (n - 1));
		return sorted[index];
	};
	const double sum = std::accumulate(sorted.begin(), sorted.end(), 0.0);
	statistics.min = sorted.front();
	statistics.median = pick(0.50);
	statistics.mean = sum / sorted.size();
	statistics.p95 = pick(0.95);
	statistics.p99 = pick(0.99);
	statistics.max = sorted.back();
	return statistics;
}

OutputLevel measureOutputLevel(const float* samples, size_t sampleCount)
{
	OutputLevel level;
	for (size_t i = 0; i < sampleCount; i++)
	{
		const float value = fabs(samples[i]);
		if (value > level.peak)
			level.peak = value;
		if (value > 1.0f)
			level.samplesAboveFullScale++;
	}
	return level;
}

void fillLinearSweep(std::vector<float>& interleaved, unsigned frameCount, unsigned channelCount,
	unsigned sampleRate, float fromHz, float toHz, float lengthSeconds)
{
	const float sweepDiff = toHz - fromHz;
	interleaved.resize((size_t)frameCount * channelCount);
	for (unsigned i = 0; i < frameCount; i++)
	{
		double t = i * 1.0 / sampleRate;
		float sample = static_cast<float>(sin(((fromHz + sweepDiff * (t / lengthSeconds) / 2) * t)
			* 2 * std::numbers::pi_v<double>));

		for (unsigned channel = 0; channel < channelCount; channel++)
			interleaved[i * channelCount + channel] = sample;
	}
}

TimedRunResult runTimedBatches(FilterEngine& engine, const float* input, float* output,
	unsigned channelCount, unsigned timedFrameCount, const TimedRunOptions& options)
{
	TimedRunResult result;
	const unsigned repeatCount = options.repeatCount < 1 ? 1 : options.repeatCount;
	result.batchSeconds.reserve(((size_t)timedFrameCount / options.batchSize) * repeatCount);

	PrecisionTimer wallTimer;
	wallTimer.start();

	PrecisionTimer batchTimer;
	// Where the scheduler ran the batches: shows whether efficiency-core
	// processing kept the calling thread on those cores.
	result.batchesOnProcessor.assign(256, 0);
	const bool realtime = options.realtime;
	winutil::UniqueHandle paceTimer(realtime ? CreateWaitableTimerExW(nullptr, nullptr,
		CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS) : nullptr);
	// The audio service calls the engine on an MMCSS thread; the class decides
	// which cores and clock speed Windows gives a thread that sleeps most of
	// the time, so a paced run asks for the same class.
	DWORD mmcssTaskIndex = 0;
	winutil::UniqueResource<MmcssTaskTraits> mmcssTask(
		realtime ? AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcssTaskIndex) : nullptr);
	if (realtime && !mmcssTask)
	{
		result.mmcssFailed = true;
		result.mmcssError = GetLastError();
	}
	LARGE_INTEGER paceFrequency = {}, paceStart = {};
	QueryPerformanceFrequency(&paceFrequency);
	QueryPerformanceCounter(&paceStart);
	unsigned long long pacedBatches = 0;

	// Waits for the start of the next batch on the audio clock. A late batch
	// is not waited for; the schedule itself never drifts.
	const auto waitForNextBatch = [&]() {
		++pacedBatches;
		LARGE_INTEGER now = {};
		QueryPerformanceCounter(&now);
		const double due = static_cast<double>(pacedBatches) * options.batchSize / options.sampleRate;
		const double elapsed = static_cast<double>(now.QuadPart - paceStart.QuadPart) / paceFrequency.QuadPart;
		if (due > elapsed)
		{
			LARGE_INTEGER wait = {};
			wait.QuadPart = -static_cast<LONGLONG>((due - elapsed) * 1e7);
			if (wait.QuadPart < 0 && SetWaitableTimer(paceTimer.get(), &wait, 0, nullptr, nullptr, FALSE))
				WaitForSingleObject(paceTimer.get(), INFINITE);
		}
	};

	const size_t batchesTotal = ((size_t)timedFrameCount / options.batchSize) * repeatCount;
	for (unsigned repetition = 0; repetition < repeatCount && !result.stopped; repetition++)
	{
		for (unsigned frame = 0; frame < timedFrameCount; frame += options.batchSize)
		{
			batchTimer.start();
			// The engine reads its float input without writing to it; its
			// signature predates const.
			engine.process(output + frame * channelCount,
				const_cast<float*>(input + frame * channelCount), options.batchSize);
			const double batchSeconds = batchTimer.stop();
			result.batchSeconds.push_back(batchSeconds);
			++result.batchesOnProcessor[GetCurrentProcessorNumber() % result.batchesOnProcessor.size()];
			if (options.progress
				&& !options.progress(TimedRunProgress{result.batchSeconds.size(), batchesTotal, batchSeconds}))
			{
				result.stopped = true;
				break;
			}
			if (paceTimer)
				waitForNextBatch();
		}
	}

	result.wallSeconds = wallTimer.stop();
	paceTimer.reset();
	mmcssTask.reset();

	// A paced run sleeps between batches, so only the batches themselves count.
	result.busySeconds = realtime
		? std::accumulate(result.batchSeconds.begin(), result.batchSeconds.end(), 0.0)
		: result.wallSeconds;
	return result;
}

void renderTail(FilterEngine& engine, const float* input, float* output, unsigned channelCount,
	unsigned timedFrameCount, unsigned tailFrames, unsigned batchSize)
{
	if (tailFrames == 0)
		return;

	// The tail continues the last repetition as one whole batch padded
	// with silence, and only its first tailFrames frames are kept. A
	// shorter block would not do: the convolution filters are built for
	// one block length and mute any other (ConvolverBank::admit), which
	// is harmless in the audio service, where LockForProcess fixes the
	// length, but would silence a rendered impulse response's end here.
	// Every filter is causal, so the padding does not change the kept
	// frames.
	std::vector<float> tailIn((size_t)batchSize * channelCount, 0.0f);
	std::vector<float> tailOut((size_t)batchSize * channelCount, 0.0f);
	const size_t tailSamples = (size_t)tailFrames * channelCount;
	std::copy_n(input + (size_t)timedFrameCount * channelCount, tailSamples, tailIn.data());
	engine.process(tailOut.data(), tailIn.data(), batchSize);
	std::copy_n(tailOut.data(), tailSamples, output + (size_t)timedFrameCount * channelCount);
}
}
