/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "diagnostics/benchmark/ImpulseResponse.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "audio/io/SndfileRAII.h"
#include "diagnostics/benchmark/MeasurementSession.h"
#include "engine/ConfigLoadTrace.h"
#include "filters/IrCache.h"
#include "text/WideString.h"
#ifdef _WIN32
#include "platform/windows/TextEncoding.h"
#endif

namespace eapo::bench
{
namespace
{
// This is the same 140 dB threshold used by
// IrCache::trailingSilenceTrimmedLength when Convolution loads a file.
constexpr double silenceRatio = 1.0e-7;
// 2 GiB of float samples while a response is measured.
constexpr unsigned long long maximumHeldSamples = (2ull << 30) / sizeof(float);

struct LoadTraceCollector final : ConfigLoadTraceSink
{
	void addEntry(const ConfigLoadTraceEntry& entry) override
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::SetupError && error.empty())
			error = entry.text;
		else if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			skipped.push_back(ConfigLineNote{entry.file, entry.line, entry.text});
	}

	std::wstring error;
	std::vector<ConfigLineNote> skipped;
};

bool lastWindowIsQuiet(const std::vector<float>& response, unsigned outputChannels,
	unsigned processedFrames, unsigned windowFrames, float peak)
{
	const float threshold = peak * static_cast<float>(silenceRatio);
	const unsigned firstFrame = processedFrames - windowFrames;
	for (unsigned frame = firstFrame; frame < processedFrames; ++frame)
	{
		for (unsigned output = 0; output < outputChannels; ++output)
		{
			const float magnitude = std::fabs(response[static_cast<size_t>(frame) * outputChannels + output]);
			if (magnitude >= threshold)
				return false;
		}
	}
	return true;
}

float responsePeak(const std::vector<float>& response)
{
	float peak = 0.0f;
	for (float sample : response)
		peak = (std::max)(peak, std::fabs(sample));
	return peak;
}

unsigned significantLength(const std::vector<float>& response, unsigned outputChannels, float peak)
{
	if (response.empty() || outputChannels == 0)
		return 0;
	if (peak == 0.0f)
		return 1;
	const float threshold = peak * static_cast<float>(silenceRatio);
	const unsigned frames = static_cast<unsigned>(response.size() / outputChannels);
	for (unsigned frame = frames; frame > 0; --frame)
	{
		for (unsigned output = 0; output < outputChannels; ++output)
		{
			if (std::fabs(response[static_cast<size_t>(frame - 1) * outputChannels + output]) > threshold)
				return frame;
		}
	}
	return 1;
}

std::wstring configPath(const std::wstring& path)
{
	if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"')
		return path;
	if (path.find_first_of(L" \t\r\n") != std::wstring::npos)
		return L"\"" + path + L"\"";
	return path;
}

std::wstring matrixChannelName(unsigned input, unsigned output)
{
	return L"EAPOXTIR_I" + std::to_wstring(input + 1) + L"_O" + std::to_wstring(output + 1);
}

std::wstring sndfileError()
{
	const char* message = sf_strerror(nullptr);
	if (message == nullptr)
		return L"libsndfile did not provide an error message";
#ifdef _WIN32
	return wintext::toWideString(message, CP_ACP);
#else
	return text::fromUtf8(message);
#endif
}
}

unsigned long long maximumPlayableSamples()
{
	return maximumIrSamples();
}

ImpulseResult measureImpulseResponse(const ImpulseRequest& request)
{
	ImpulseResult result;
	if (request.setup.host != EngineHost::Benchmark)
	{
		result.loadError = L"An impulse measurement requires EngineHost::Benchmark";
		return result;
	}
	if (request.bufferFrames == 0 || request.setup.sampleRate <= 0.0f
		|| request.setup.inputChannelCount == 0 || request.setup.outputChannelCount == 0
		|| !std::isfinite(request.maxSeconds) || request.maxSeconds <= 0.0)
	{
		result.loadError = L"The sample rate, channel counts, buffer frame count and maximum length must be greater than zero";
		return result;
	}

	result.loadError = configurationReadError(request.setup.customPath);
	if (!result.loadError.empty())
		return result;

	result.sampleRate = static_cast<unsigned>(request.setup.sampleRate);
	result.inputChannels = request.setup.inputChannelCount;
	result.outputChannels = request.setup.outputChannelCount;
	const double requestedFrames = request.maxSeconds * result.sampleRate;
	const double requestedBlocks = std::ceil(requestedFrames / request.bufferFrames);
	if (requestedBlocks > (std::numeric_limits<unsigned>::max)() / request.bufferFrames)
	{
		result.loadError = L"The requested impulse response is too long";
		return result;
	}
	const unsigned maximumFrames = static_cast<unsigned>(requestedBlocks) * request.bufferFrames;
	// Every input's whole answer is held until the common length is known,
	// and then once more as the matrix: 32 channels at 96 kHz for 60 seconds
	// would be 22 GiB. Refuse what cannot be held before allocating any of it.
	const unsigned long long heldSamples = 2ull * result.inputChannels * result.outputChannels * maximumFrames;
	if (heldSamples > maximumHeldSamples)
	{
		result.tooLarge = true;
		return result;
	}
	// Every input is rendered to the limit. Silence does not end it: a
	// configuration may answer on one output at once and on another seconds
	// later (Copy: R=L, Channel: R, Delay: 2000 ms). The response was cut
	// when it still sounds in the last stretch before the limit.
	const unsigned quietWindowFrames = (std::max)(request.bufferFrames,
		(std::min)(static_cast<unsigned>(std::ceil(result.sampleRate * 1.0)), maximumFrames / 2));
	std::vector<std::vector<float>> responses(result.inputChannels);

	for (unsigned inputChannel = 0; inputChannel < result.inputChannels; ++inputChannel)
	{
		FilterEngine engine;
		LoadTraceCollector trace;
		engine.setLoadTraceSink(&trace);
		EngineSetup setup = request.setup;
		setup.maxFrameCount = request.bufferFrames;
		engine.initialize(setup);
		engine.setLoadTraceSink(nullptr);
		if (!trace.error.empty())
		{
			result.loaded = false;
			result.loadError = trace.error;
			result.matrix.clear();
			return result;
		}
		result.loaded = true;
		// Every input loads the same configuration; one list is enough.
		if (inputChannel == 0)
			result.skippedLines = trace.skipped;

		std::vector<float> input(static_cast<size_t>(request.bufferFrames) * result.inputChannels, 0.0f);
		std::vector<float> output(static_cast<size_t>(request.bufferFrames) * result.outputChannels, 0.0f);
		input[inputChannel] = 1.0f;
		std::vector<float>& response = responses[inputChannel];
		response.reserve(static_cast<size_t>(maximumFrames) * result.outputChannels);
		unsigned processedFrames = 0;
		float peak = 0.0f;
		bool diedAway = false;
		while (processedFrames < maximumFrames)
		{
			engine.process(output.data(), input.data(), request.bufferFrames);
			response.insert(response.end(), output.cbegin(), output.cend());
			for (float sample : output)
				peak = (std::max)(peak, std::fabs(sample));
			processedFrames += request.bufferFrames;
			std::fill(input.begin(), input.end(), 0.0f);

			if (request.progress)
			{
				const double workDone = static_cast<double>(inputChannel) * maximumFrames + processedFrames;
				const double workTotal = static_cast<double>(result.inputChannels) * maximumFrames;
				if (!request.progress((std::min)(1.0, workDone / workTotal)))
				{
					result.stopped = true;
					break;
				}
			}
		}
		if (result.stopped)
			break;
		if (peak > 0.0f && processedFrames >= quietWindowFrames)
		{
			diedAway = lastWindowIsQuiet(response, result.outputChannels, processedFrames,
				(std::min)(quietWindowFrames, processedFrames), peak);
		}
		if (!diedAway && peak > 0.0f)
			result.reachedLimit = true;
		// Nothing sounded, and the configuration delays its output past the
		// limit (Delay: 6000 ms under a limit of 5 seconds): the answer was
		// still to come, so the response was cut too.
		if (peak == 0.0f)
		{
			unsigned longestDelay = 0;
			for (unsigned delay : engine.getRealLatencyByChannel())
				longestDelay = (std::max)(longestDelay, delay);
			if (longestDelay >= processedFrames)
				result.reachedLimit = true;
		}
	}

	std::vector<float> peaks(result.inputChannels, 0.0f);
	for (unsigned input = 0; input < result.inputChannels; ++input)
	{
		peaks[input] = responsePeak(responses[input]);
		result.frames = (std::max)(result.frames,
			significantLength(responses[input], result.outputChannels, peaks[input]));
	}
	if (result.frames == 0)
		return result;

	const size_t matrixChannels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	result.matrix.assign(static_cast<size_t>(result.frames) * matrixChannels, 0.0f);
	for (unsigned input = 0; input < result.inputChannels; ++input)
	{
		const std::vector<float>& response = responses[input];
		const unsigned availableFrames = static_cast<unsigned>(response.size() / result.outputChannels);
		for (unsigned frame = 0; frame < (std::min)(result.frames, availableFrames); ++frame)
		{
			for (unsigned output = 0; output < result.outputChannels; ++output)
			{
				const float sample = response[static_cast<size_t>(frame) * result.outputChannels + output];
				result.matrix[static_cast<size_t>(frame) * matrixChannels
					+ static_cast<size_t>(input) * result.outputChannels + output] = sample;
			}
		}

		if (peaks[input] > 0.0f)
		{
			const float threshold = peaks[input] * static_cast<float>(silenceRatio);
			for (unsigned output = 0; output < result.outputChannels && !result.mixesChannels; ++output)
			{
				if (input == output)
					continue;
				for (unsigned frame = 0; frame < availableFrames; ++frame)
				{
					if (std::fabs(response[static_cast<size_t>(frame) * result.outputChannels + output]) > threshold)
					{
						result.mixesChannels = true;
						break;
					}
				}
			}
		}
	}
	return result;
}

std::vector<float> straightResponse(const ImpulseResult& result)
{
	if (result.mixesChannels || result.frames == 0 || result.outputChannels == 0
		|| result.inputChannels == 0)
	{
		return {};
	}
	const size_t matrixChannels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	if (result.matrix.size() < static_cast<size_t>(result.frames) * matrixChannels)
		return {};

	std::vector<float> response(static_cast<size_t>(result.frames) * result.outputChannels, 0.0f);
	for (unsigned frame = 0; frame < result.frames; ++frame)
	{
		for (unsigned output = 0; output < result.outputChannels; ++output)
		{
			if (output < result.inputChannels)
			{
				response[static_cast<size_t>(frame) * result.outputChannels + output]
					= result.matrix[static_cast<size_t>(frame) * matrixChannels
						+ static_cast<size_t>(output) * result.outputChannels + output];
			}
		}
	}
	return response;
}

std::wstring reproductionLines(const ImpulseResult& result, const std::wstring& fileName,
	const std::vector<std::wstring>& channelNames)
{
	if (!result.mixesChannels)
	{
		// Convolution maps the file's channels onto the selected channels in
		// order. The file is one channel per device channel, so the lines
		// select them all: included under "Channel: R", the right channel
		// would otherwise get the left channel's response. An Include restores
		// the includer's selection afterwards.
		if (result.outputChannels == 0 || channelNames.size() < result.outputChannels)
			return L"";
		std::wstring selection = L"Channel:";
		for (unsigned output = 0; output < result.outputChannels; ++output)
			selection += L" " + channelNames[output];
		return selection + L"\nConvolution: " + configPath(fileName);
	}
	if (result.inputChannels == 0 || result.outputChannels == 0
		|| channelNames.size() < (std::max)(result.inputChannels, result.outputChannels))
	{
		return L"";
	}

	std::wstring copies = L"Copy:";
	std::wstring convolution = L"MultiConvolution:";
	for (unsigned input = 0; input < result.inputChannels; ++input)
	{
		for (unsigned output = 0; output < result.outputChannels; ++output)
		{
			const std::wstring name = matrixChannelName(input, output);
			copies += L" " + name + L"=" + channelNames[input];
			const size_t fileChannel = static_cast<size_t>(input) * result.outputChannels + output;
			convolution += L" " + name + L"=" + std::to_wstring(fileChannel);
		}
	}
	convolution += L" " + configPath(fileName);

	std::wstring sums = L"Copy:";
	for (unsigned output = 0; output < result.outputChannels; ++output)
	{
		sums += L" " + channelNames[output] + L"=";
		for (unsigned input = 0; input < result.inputChannels; ++input)
		{
			if (input != 0)
				sums += L"+";
			sums += matrixChannelName(input, output);
		}
	}
	return copies + L"\n" + convolution + L"\n" + sums;
}

bool writeFloatWav(const std::wstring& path, const float* interleaved, unsigned frames,
	unsigned channels, unsigned sampleRate, std::wstring& error)
{
	error.clear();
	if (path.empty() || channels == 0 || sampleRate == 0 || (frames != 0 && interleaved == nullptr))
	{
		error = L"The WAV path, channel count, sample rate and sample buffer must be valid";
		return false;
	}

	SF_INFO info = {};
	info.frames = frames;
	info.samplerate = static_cast<int>(sampleRate);
	info.channels = static_cast<int>(channels);
	info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
#ifdef _WIN32
	sndfile::Handle file(sf_wchar_open(path.c_str(), SFM_WRITE, &info));
#else
	sndfile::Handle file(sf_open(text::toUtf8(path).c_str(), SFM_WRITE, &info));
#endif
	if (!file)
	{
		error = sndfileError();
		return false;
	}

	sf_count_t writtenFrames = 0;
	while (writtenFrames < frames)
	{
		const sf_count_t written = sf_writef_float(file.get(),
			interleaved + static_cast<size_t>(writtenFrames) * channels, frames - writtenFrames);
		if (written <= 0)
		{
			error = sndfileError();
			return false;
		}
		writtenFrames += written;
	}
	return true;
}
}
