/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "diagnostics/benchmark/MeasurementSession.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <system_error>

#include "diagnostics/benchmark/ProcessMemory.h"
#include "diagnostics/performance/PrecisionTimer.h"
#include "engine/ConfigLoadTrace.h"
#include "engine/ConfigurationFileReader.h"
#include "text/WideString.h"
#ifdef _WIN32
#include "platform/windows/Win32Error.h"
#endif

namespace eapo::bench
{
namespace
{
struct LoadTraceCollector final : ConfigLoadTraceSink
{
	void addEntry(const ConfigLoadTraceEntry& entry) override
	{
		entries.push_back(entry);
	}

	const ConfigLoadTraceEntry* setupError() const
	{
		const auto found = std::find_if(entries.cbegin(), entries.cend(), [](const ConfigLoadTraceEntry& entry) {
			return entry.kind == ConfigLoadTraceEntry::Kind::SetupError;
		});
		return found == entries.cend() ? nullptr : &*found;
	}

	std::vector<ConfigLineNote> skippedLines() const
	{
		std::vector<ConfigLineNote> lines;
		for (const ConfigLoadTraceEntry& entry : entries)
		{
			if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
				lines.push_back(ConfigLineNote{entry.file, entry.line, entry.text, text::trim(entry.source)});
		}
		return lines;
	}

	std::vector<ConfigLoadTraceEntry> entries;
};

std::wstring openErrorMessage(DWORD error)
{
#ifdef _WIN32
	return win32::errorMessage(error);
#else
	return text::fromUtf8(std::system_category().message(static_cast<int>(error)));
#endif
}

bool validFrameProduct(size_t frames, unsigned channels)
{
	return channels != 0 && frames <= (std::numeric_limits<size_t>::max)() / channels;
}
}

std::wstring describeLine(const ConfigLineNote& note)
{
	std::wstring text = note.text;
	if (note.line > 0)
	{
		const size_t slash = note.file.find_last_of(L"\\/");
		const std::wstring name = slash == std::wstring::npos ? note.file : note.file.substr(slash + 1);
		text += L" (line " + std::to_wstring(note.line) + L" of " + name + L")";
	}
	return text;
}

std::wstring configurationReadError(const std::wstring& path)
{
	if (path.empty())
		return L"";

	ConfigurationFileReader::ReadResult read = ConfigurationFileReader::readWithRetryResult(path);
	if (read.openError != ERROR_SUCCESS)
	{
		return L"Error while reading configuration file " + path + L": "
			+ openErrorMessage(read.openError);
	}
	if (!read.stream.good())
		return L"Error while reading configuration file " + path;
	return L"";
}

SessionResult runSession(const SessionRequest& request)
{
	SessionResult result;
	if (request.progress && !request.progress(SessionProgress{}))
	{
		result.stopped = true;
		return result;
	}

	if (request.setup.host != EngineHost::Benchmark)
	{
		result.loadError = L"A measurement session requires EngineHost::Benchmark";
		return result;
	}
	if (request.bufferFrames == 0 || request.setup.sampleRate <= 0.0f
		|| request.setup.inputChannelCount == 0 || request.setup.outputChannelCount == 0)
	{
		result.loadError = L"The sample rate, channel counts and buffer frame count must be greater than zero";
		return result;
	}
	if (request.setup.inputChannelCount != request.setup.outputChannelCount)
	{
		result.loadError = L"A timed measurement requires equal input and output channel counts";
		return result;
	}
	if (!std::isfinite(request.seconds) || request.seconds < 0.0)
	{
		result.loadError = L"The measurement length must be a finite, non-negative number";
		return result;
	}

	result.loadError = configurationReadError(request.setup.customPath);
	if (!result.loadError.empty())
		return result;

	const unsigned sampleRate = static_cast<unsigned>(request.setup.sampleRate);
	const unsigned channels = request.setup.inputChannelCount;
	std::vector<float> input;
	unsigned frames = 0;
	if (request.input.empty())
	{
		const double requestedFrames = request.seconds * sampleRate;
		if (requestedFrames > (std::numeric_limits<unsigned>::max)())
		{
			result.loadError = L"The requested measurement is too long";
			return result;
		}
		frames = static_cast<unsigned>(requestedFrames);
		if (!validFrameProduct(frames, channels))
		{
			result.loadError = L"The requested measurement buffer is too large";
			return result;
		}
		fillLinearSweep(input, frames, channels, sampleRate, 20.0f, 20000.0f,
			static_cast<float>(request.seconds));
	}
	else
	{
		if (request.input.size() % channels != 0
			|| request.input.size() / channels > (std::numeric_limits<unsigned>::max)())
		{
			result.loadError = L"The input does not contain a whole, supported number of frames";
			return result;
		}
		frames = static_cast<unsigned>(request.input.size() / channels);
		input = request.input;
	}

	const unsigned timedFrames = frames - frames % request.bufferFrames;
	std::vector<float> output(static_cast<size_t>(timedFrames) * channels, 0.0f);
	const unsigned long long memoryBeforeEngine = processPrivateBytes();
	unsigned long long peakMemory = 0;
	const auto sampleMemory = [&]() {
		const unsigned long long current = processPrivateBytes();
		if (memoryBeforeEngine != 0 && current >= memoryBeforeEngine)
			peakMemory = (std::max)(peakMemory, current - memoryBeforeEngine);
	};

	FilterEngine engine(request.commands);
	LoadTraceCollector trace;
	engine.setLoadTraceSink(&trace);
	EngineSetup setup = request.setup;
	setup.maxFrameCount = request.bufferFrames;
	PrecisionTimer loadTimer;
	loadTimer.start();
	engine.initialize(setup);
	result.loadSeconds = loadTimer.stop();
	engine.setLoadTraceSink(nullptr);
	sampleMemory();

	if (const ConfigLoadTraceEntry* error = trace.setupError())
	{
		result.loadError = error->text;
		result.loadFailure = ConfigLineNote{error->file, error->line, error->text, text::trim(error->source)};
		result.peakMemoryBytes = peakMemory;
		return result;
	}
	result.loaded = true;
	result.skippedLines = trace.skippedLines();
	result.limitSeconds = static_cast<double>(request.bufferFrames) / sampleRate;

	TimedRunOptions options;
	options.batchSize = request.bufferFrames;
	options.repeatCount = 1;
	options.sampleRate = sampleRate;
	options.realtime = true;
	double nextMemorySampleSeconds = 0.1;
	options.progress = [&](const TimedRunProgress& progress) {
		const double audioSeconds = static_cast<double>(progress.batchesDone) * request.bufferFrames / sampleRate;
		if (audioSeconds >= nextMemorySampleSeconds)
		{
			sampleMemory();
			while (nextMemorySampleSeconds <= audioSeconds)
				nextMemorySampleSeconds += 0.1;
		}
		if (!request.progress)
			return true;
		return request.progress(SessionProgress{SessionProgress::Stage::Measuring,
			progress.batchesDone, progress.batchesTotal, progress.lastBatchSeconds});
	};

	result.run = runTimedBatches(engine, input.data(), output.data(), channels, timedFrames, options);
	result.stopped = result.run.stopped;
	sampleMemory();
	result.peakMemoryBytes = peakMemory;
	result.statistics = summarizeBatches(result.run.batchSeconds);
	result.batchesOverLimit = countBatchesOver(result.run.batchSeconds, result.limitSeconds);
	const double processedAudioSeconds = static_cast<double>(result.run.batchSeconds.size())
		* request.bufferFrames / sampleRate;
	if (processedAudioSeconds > 0.0)
		result.coreLoad = result.run.busySeconds / processedAudioSeconds;
	const size_t processedSamples = result.run.batchSeconds.size()
		* static_cast<size_t>(request.bufferFrames) * channels;
	result.output = measureOutputLevel(output.data(), (std::min)(processedSamples, output.size()));

	// Per-channel latency is not synchronized with processing. The timed loop has
	// returned, so no engine.process call can overlap these reads.
	result.latencyFrames = engine.getRealLatency();
	result.latencyFramesByChannel = engine.getRealLatencyByChannel();
	if (!result.stopped)
	{
		result.verdict = judge(VerdictInput{result.statistics, result.batchesOverLimit,
			result.limitSeconds, result.output});
	}
	return result;
}
}
