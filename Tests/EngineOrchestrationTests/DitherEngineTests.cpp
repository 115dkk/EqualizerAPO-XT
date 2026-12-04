/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	End-to-end coverage for deferred Dither placement, last-line selection,
	configuration gates, automatic depth, analysis mode and output channels.
*/

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "EngineOrchestrationTestSupport.h"

namespace
{
std::vector<float> processConstantBlock(FilterEngine& engine,
	unsigned channels, unsigned frames)
{
	std::vector<float> input(static_cast<size_t>(channels) * frames);
	std::vector<float> output(input.size(), 0.0f);
	for (unsigned frame = 0; frame < frames; ++frame)
	{
		for (unsigned channel = 0; channel < channels; ++channel)
		{
			input[static_cast<size_t>(frame) * channels + channel]
				= 0.1234567f + 0.03125f * static_cast<float>(channel);
		}
	}
	engine.process(output.data(), input.data(), frames);
	return output;
}

bool isQuantized(float sample, double scale)
{
	const double scaled = static_cast<double>(sample) * scale;
	return scaled == std::round(scaled);
}

bool allQuantized(const std::vector<float>& samples, double scale)
{
	return std::all_of(samples.begin(), samples.end(),
		[scale](float sample) {return isQuantized(sample, scale);});
}

bool anyNotQuantized(const std::vector<float>& samples, double scale)
{
	return std::any_of(samples.begin(), samples.end(),
		[scale](float sample) {return !isQuantized(sample, scale);});
}
}

TEST_CASE(EngineOrchestrationTests, testDitherRunsAfterFollowingFilters)
{
	const std::wstring config = writeConfig(harness, L"dither_last.txt",
		"Dither: TPDF 16\n"
		"Preamp: -3.1 dB\n");
	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, config);
	const std::vector<float> output = processConstantBlock(engine, 2, 480);
	harness.expectTrue(allQuantized(output, 32768.0),
		"Dither quantizes after a filter written below its config line");
}

TEST_CASE(EngineOrchestrationTests, testLastDitherLineWins)
{
	const std::wstring disabledConfig = writeConfig(harness, L"dither_disabled.txt",
		"Dither: TPDF 16\n"
		"Dither: Off\n");
	FilterEngine disabledEngine;
	initializeEngine(disabledEngine, 48000, 2, 480, disabledConfig);
	const std::vector<float> disabledOutput = processConstantBlock(disabledEngine, 2, 480);
	harness.expectTrue(anyNotQuantized(disabledOutput, 32768.0),
		"a later Dither Off disables an earlier request");

	const std::wstring enabledConfig = writeConfig(harness, L"dither_enabled.txt",
		"Dither: Off\n"
		"Dither: NJAD 24\n");
	FilterEngine enabledEngine;
	initializeEngine(enabledEngine, 48000, 2, 480, enabledConfig);
	const std::vector<float> enabledOutput = processConstantBlock(enabledEngine, 2, 480);
	harness.expectTrue(allQuantized(enabledOutput, 8388608.0),
		"a later NJAD request replaces an earlier Dither Off");
}

TEST_CASE(EngineOrchestrationTests, testDitherUnderMismatchedDeviceIsIgnored)
{
	const std::wstring config = writeConfig(harness, L"dither_device_gate.txt",
		"Device: never-matches\n"
		"Dither: TPDF 16\n");
	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, config);
	const std::vector<float> output = processConstantBlock(engine, 2, 480);
	harness.expectTrue(anyNotQuantized(output, 32768.0),
		"a Dither line behind a closed Device gate is ignored");
}

TEST_CASE(EngineOrchestrationTests, testDitherAutoDepth)
{
	const std::wstring floatConfig = writeConfig(harness, L"dither_auto_float.txt",
		"Dither: TPDF auto\n");
	EngineSetup floatSetup = testEngineSetup(48000, 2, 2, 480, floatConfig);
	floatSetup.outputPcmBits = 0;
	FilterEngine floatEngine;
	floatEngine.initialize(floatSetup);
	const std::vector<float> floatOutput = processConstantBlock(floatEngine, 2, 480);
	harness.expectTrue(anyNotQuantized(floatOutput, 32768.0),
		"Dither auto does nothing when the output is float or unknown");

	const std::wstring pcmConfig = writeConfig(harness, L"dither_auto_pcm.txt",
		"Dither: TPDF auto\n");
	EngineSetup pcmSetup = testEngineSetup(48000, 2, 2, 480, pcmConfig);
	pcmSetup.outputPcmBits = 16;
	FilterEngine pcmEngine;
	pcmEngine.initialize(pcmSetup);
	const std::vector<float> pcmOutput = processConstantBlock(pcmEngine, 2, 480);
	harness.expectTrue(allQuantized(pcmOutput, 32768.0),
		"Dither auto uses a 16-bit PCM output depth");
}

TEST_CASE(EngineOrchestrationTests, testDitherIsDisabledInAnalysisMode)
{
	const std::wstring config = writeConfig(harness, L"dither_analysis.txt",
		"Dither: TPDF 16\n");
	FilterEngine engine;
	engine.setAnalysisMode(true);
	engine.initialize(testEngineSetup(48000, 2, 2, 480, config));
	const std::vector<float> output = processConstantBlock(engine, 2, 480);
	harness.expectTrue(anyNotQuantized(output, 32768.0),
		"analysis mode contains no dither noise or quantization");
}

TEST_CASE(EngineOrchestrationTests, testDitherProcessesEveryOutputChannel)
{
	for (unsigned channels : {2U, 6U})
	{
		const std::wstring config = writeConfig(harness,
			channels == 2 ? L"dither_two_channels.txt" : L"dither_six_channels.txt",
			"Dither: TPDF 16\n");
		FilterEngine engine;
		initializeEngine(engine, 48000, channels, 480, config);
		const std::vector<float> output = processConstantBlock(engine, channels, 480);
		harness.expectTrue(allQuantized(output, 32768.0),
			"Dither quantizes every output channel");
	}
}
