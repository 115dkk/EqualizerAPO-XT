/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

#include "diagnostics/benchmark/ImpulseResponse.h"
#include "filters/NewChannelCommand.h"
#include "EngineOrchestrationTestSupport.h"

namespace
{
constexpr unsigned impulseSampleRate = 48000;
constexpr unsigned impulseChannels = 2;
constexpr unsigned impulseBufferFrames = 480;

eapo::bench::ImpulseRequest impulseRequest(const std::wstring& configPath, double maxSeconds = 2.0)
{
	eapo::bench::ImpulseRequest request;
	request.setup = testEngineSetup(impulseSampleRate, impulseChannels, impulseChannels,
		impulseBufferFrames, configPath);
	request.setup.host = EngineHost::Benchmark;
	request.setup.manageProcessorMinimum = false;
	request.setup.efficiencyCoreProcessing = false;
	request.bufferFrames = impulseBufferFrames;
	request.maxSeconds = maxSeconds;
	return request;
}

float minusSixDb()
{
	return static_cast<float>(std::pow(10.0, -6.0 / 20.0));
}

std::vector<float> deterministicStereoNoise(unsigned frames)
{
	std::vector<float> input(static_cast<size_t>(frames) * 2);
	uint32_t left = 0x12345678u;
	uint32_t right = 0x9abcdef0u;
	for (unsigned frame = 0; frame < frames; ++frame)
	{
		left = left * 1664525u + 1013904223u;
		right = right * 22695477u + 1u;
		const int leftValue = static_cast<int>((left >> 16) & 0xffffu) - 32768;
		const int rightValue = static_cast<int>((right >> 16) & 0xffffu) - 32768;
		input[static_cast<size_t>(frame) * 2] = static_cast<float>(leftValue) / 131072.0f;
		input[static_cast<size_t>(frame) * 2 + 1] = static_cast<float>(rightValue) / 131072.0f;
	}
	return input;
}

std::vector<float> processInBlocks(const std::wstring& configPath, const std::vector<float>& input)
{
	FilterEngine engine;
	initializeEngine(engine, impulseSampleRate, impulseChannels, impulseBufferFrames, configPath);
	std::vector<float> output(input.size(), 0.0f);
	for (size_t firstSample = 0; firstSample < input.size();
		firstSample += static_cast<size_t>(impulseBufferFrames) * impulseChannels)
	{
		engine.process(output.data() + firstSample,
			const_cast<float*>(input.data() + firstSample), impulseBufferFrames);
	}
	return output;
}

struct RoundTripResult
{
	unsigned impulseFrames = 0;
	double maximumDifference = 0.0;
	std::wstring reproduction;
};

RoundTripResult checkRoundTrip(test::Harness& harness, const std::wstring& originalName,
	const std::string& originalText, const std::wstring& matrixName,
	const std::wstring& reproducedName, double tolerance)
{
	const std::wstring originalConfig = writeConfig(harness, originalName, originalText);
	const eapo::bench::ImpulseResult impulse = eapo::bench::measureImpulseResponse(
		impulseRequest(originalConfig, 2.0));
	harness.require(impulse.loaded, "the round-trip source configuration loads");
	harness.require(impulse.mixesChannels, "the round-trip source mixes channels");

	const std::wstring matrixPath = testFilePath(matrixName);
	std::wstring wavError;
	harness.require(eapo::bench::writeFloatWav(matrixPath, impulse.matrix.data(), impulse.frames,
		impulse.inputChannels * impulse.outputChannels, impulse.sampleRate, wavError),
		"the matrix impulse response is written as float WAV");
	const std::wstring lines = eapo::bench::reproductionLines(impulse, matrixName, {L"L", L"R"});
	harness.require(!lines.empty(), "mixing impulse response produces reproduction lines");
	const std::wstring reproducedConfig = writeConfig(harness, reproducedName, toNarrow(lines) + "\n");

	constexpr unsigned noiseFrames = 2 * impulseSampleRate;
	const std::vector<float> input = deterministicStereoNoise(noiseFrames);
	const std::vector<float> original = processInBlocks(originalConfig, input);
	const std::vector<float> reproduced = processInBlocks(reproducedConfig, input);
	double maximumDifference = 0.0;
	const size_t firstComparedSample = static_cast<size_t>(impulseBufferFrames) * impulseChannels;
	for (size_t sample = firstComparedSample; sample < original.size(); ++sample)
	{
		maximumDifference = (std::max)(maximumDifference,
			static_cast<double>(std::fabs(original[sample] - reproduced[sample])));
	}
	harness.expectTrue(maximumDifference <= tolerance,
		"the matrix reproduction agrees with the original after the first buffer");
	return {impulse.frames, maximumDifference, lines};
}
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseMeasuresStraightGain)
{
	const std::wstring config = writeConfig(harness, L"impulse-minus-six.txt", "Preamp: -6 dB\n");
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(impulseRequest(config));
	harness.require(result.loaded, "the impulse configuration loads");
	harness.expectFalse(result.mixesChannels, "a preamp does not mix channels");
	harness.expectFalse(result.reachedLimit, "a one-sample response dies before the limit");
	harness.require(result.frames >= 1, "the response retains its first frame");
	const size_t matrixChannels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	harness.expectNear(result.matrix[0], minusSixDb(), 1e-6,
		"input zero reaches output zero with -6 dB gain");
	harness.expectEqual(result.matrix[1], 0.0f, "input zero does not reach output one");
	const std::vector<float> straight = eapo::bench::straightResponse(result);
	harness.requireEqual(straight.size(), static_cast<size_t>(result.frames) * 2,
		"the straight response has two file channels");
	harness.expectNear(straight[0], minusSixDb(), 1e-6,
		"the straight file's left channel has the diagonal response");
	harness.expectNear(straight[1], minusSixDb(), 1e-6,
		"the straight file's right channel has the diagonal response");
	harness.expectTrue(eapo::bench::reproductionLines(result, L"straight.wav", {L"L", L"R"})
		== L"Channel: L R\nConvolution: straight.wav",
		"a diagonal response selects the measured channels, then convolves");
	harness.expectEqual(matrixChannels, size_t{4}, "the stereo matrix has four file channels");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseKeepsDelay)
{
	const std::wstring config = writeConfig(harness, L"impulse-delay.txt", "Delay: 10 ms\n");
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(impulseRequest(config));
	harness.require(result.loaded, "the delay configuration loads");
	harness.require(result.frames > 480, "the delayed peak remains in the saved response");
	const size_t matrixChannels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	harness.expectNear(result.matrix[static_cast<size_t>(480) * matrixChannels], 1.0, 1e-6,
		"a 10 ms delay at 48 kHz puts the left peak at frame 480");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseWaitsThroughLongDelay)
{
	const std::wstring config = writeConfig(harness, L"impulse-long-delay.txt", "Delay: 700 ms\n");
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(
		impulseRequest(config, 3.0));
	harness.require(result.loaded, "the long-delay configuration loads");
	harness.require(result.frames > 33600, "silence before the first sound does not end the measurement");
	const size_t matrixChannels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	harness.expectNear(result.matrix[static_cast<size_t>(33600) * matrixChannels], 1.0, 1e-6,
		"a 700 ms delay at 48 kHz puts the left peak at frame 33600");
	harness.expectFalse(result.reachedLimit, "the delayed response dies away before the limit");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseKeepsAnAnswerAfterALongSilence)
{
	// The left input answers on the left at once and on the right two seconds
	// later. A measurement that ended after a quiet second lost the second.
	const std::wstring config = writeConfig(harness, L"impulse-late-answer.txt",
		"Copy: R=L\nChannel: R\nDelay: 2000 ms\n");
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(
		impulseRequest(config, 4.0));
	harness.require(result.loaded, "the late-answer configuration loads");
	harness.require(result.frames > 96000, "the response reaches past the late answer");
	const size_t matrixChannels = static_cast<size_t>(result.inputChannels) * result.outputChannels;
	harness.expectNear(result.matrix[0], 1.0, 1e-6, "the left input answers on the left at once");
	harness.expectNear(result.matrix[static_cast<size_t>(96000) * matrixChannels + 1], 1.0, 1e-6,
		"and on the right at frame 96000");
	harness.expectTrue(result.mixesChannels, "the configuration mixes channels");
	harness.expectFalse(result.reachedLimit, "nothing sounds in the last second before the limit");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseRefusesWhatItCannotHold)
{
	// 32 channels at 96 kHz for 60 seconds would hold 22 GiB of samples.
	const std::wstring config = writeConfig(harness, L"impulse-large.txt", "Preamp: -6 dB\n");
	eapo::bench::ImpulseRequest request;
	request.setup = testEngineSetup(96000, 32, 32, 960, config);
	request.setup.host = EngineHost::Benchmark;
	request.setup.manageProcessorMinimum = false;
	request.setup.efficiencyCoreProcessing = false;
	request.bufferFrames = 960;
	request.maxSeconds = 60.0;
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(request);
	harness.expectTrue(result.tooLarge, "the measurement is refused before anything is allocated");
	harness.expectTrue(result.matrix.empty(), "and holds nothing");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseKeepsItsChannelsUnderAnotherSelection)
{
	// Only the right channel is attenuated. Included under "Channel: R", a
	// file without its own selection would give the right channel the left
	// channel's response and lose the attenuation.
	const std::wstring source = writeConfig(harness, L"impulse-right-only.txt", "Channel: R\nPreamp: -6 dB\n");
	const eapo::bench::ImpulseResult impulse = eapo::bench::measureImpulseResponse(impulseRequest(source));
	harness.require(impulse.loaded && !impulse.mixesChannels, "the right-only configuration is measured without mixing");
	const std::vector<float> straight = eapo::bench::straightResponse(impulse);
	std::wstring wavError;
	harness.require(eapo::bench::writeFloatWav(testFilePath(L"impulse-right-only.wav"), straight.data(), impulse.frames,
		impulse.outputChannels, impulse.sampleRate, wavError), "the response is written");
	const std::wstring lines = eapo::bench::reproductionLines(impulse, L"impulse-right-only.wav", {L"L", L"R"});
	writeConfig(harness, L"impulse-right-only-lines.txt", toNarrow(lines) + "\n");
	const std::wstring includer = writeConfig(harness, L"impulse-right-only-includer.txt",
		"Channel: R\nInclude: impulse-right-only-lines.txt\n");

	FilterEngine engine;
	initializeEngine(engine, impulseSampleRate, impulseChannels, impulseBufferFrames, includer);
	processDcBlock(engine, 1.0f, 1.0f, impulseBufferFrames);
	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, impulseBufferFrames);
	harness.expectNear(output[output.size() - 2], 1.0, 1e-4, "the left channel is untouched");
	harness.expectNear(output[output.size() - 1], minusSixDb(), 1e-4, "the right channel keeps its own response");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseSaysWhenTheAnswerComesAfterTheLimit)
{
	const std::wstring config = writeConfig(harness, L"impulse-after-limit.txt", "Delay: 1500 ms\n");
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(impulseRequest(config, 1.0));
	harness.require(result.loaded, "the delayed configuration loads");
	harness.expectTrue(result.reachedLimit, "a response still to come at the limit counts as cut");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseOfSilenceIsNotCut)
{
	const std::wstring config = writeConfig(harness, L"impulse-silent.txt", "Copy: L=0*L R=0*R\n");
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(
		impulseRequest(config, 1.0));
	harness.require(result.loaded, "the silent configuration loads");
	harness.expectFalse(result.reachedLimit, "a response that never sounds was not cut short");
	harness.expectFalse(result.mixesChannels, "a silent response mixes nothing");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseReproducesCrossfeedAndFilteredDelay)
{
	const std::string crossfeed = "Copy: L=L+0.5*R R=R+0.25*L\n";
	const RoundTripResult plain = checkRoundTrip(harness,
		L"impulse-crossfeed-source.txt", crossfeed,
		L"impulse-crossfeed-matrix.wav", L"impulse-crossfeed-reproduced.txt", 1e-5);
	const std::wstring expectedLines =
		L"Copy: EAPOXTIR_I1_O1=L EAPOXTIR_I1_O2=L EAPOXTIR_I2_O1=R EAPOXTIR_I2_O2=R\n"
		L"MultiConvolution: EAPOXTIR_I1_O1=0 EAPOXTIR_I1_O2=1 EAPOXTIR_I2_O1=2 EAPOXTIR_I2_O2=3 impulse-crossfeed-matrix.wav\n"
		L"Copy: L=EAPOXTIR_I1_O1+EAPOXTIR_I2_O1 R=EAPOXTIR_I1_O2+EAPOXTIR_I2_O2";
	harness.expectTrue(plain.reproduction == expectedLines,
		"crossfeed reproduction uses the stable virtual-channel matrix mapping");
	for (const std::wstring& name : {L"EAPOXTIR_I1_O1", L"EAPOXTIR_I1_O2",
		L"EAPOXTIR_I2_O1", L"EAPOXTIR_I2_O2"})
	{
		harness.expectEqual(static_cast<int>(NewChannelCommand::judgeName(name, {L"L", L"R"})),
			static_cast<int>(NewChannelCommand::Problem::None),
			"a generated matrix channel obeys the virtual-channel name rules");
	}

	const std::string filtered = crossfeed
		+ "Filter: ON PK Fc 1000 Hz Gain -6 dB Q 1.41\n"
		+ "Channel: R\n"
		+ "Delay: 3 ms\n";
	const RoundTripResult withFilter = checkRoundTrip(harness,
		L"impulse-filter-delay-source.txt", filtered,
		L"impulse-filter-delay-matrix.wav", L"impulse-filter-delay-reproduced.txt", 1e-4);
	std::printf("Impulse round trip plain: frames=%u maxDifference=%.17g\n",
		plain.impulseFrames, plain.maximumDifference);
	std::printf("Impulse round trip filtered-delay: frames=%u maxDifference=%.17g\n",
		withFilter.impulseFrames, withFilter.maximumDifference);
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseReportsMaximumLength)
{
	const std::wstring config = writeConfig(harness, L"impulse-limit.txt",
		"Filter: ON PK Fc 20 Hz Gain 12 dB Q 1000\n");
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(
		impulseRequest(config, 0.25));
	harness.require(result.loaded, "the resonant-filter configuration loads");
	harness.expectTrue(result.reachedLimit, "the high-Q low-frequency response remains live at 0.25 seconds");
	const int frameDifference = static_cast<int>(result.frames) - static_cast<int>(impulseSampleRate / 4);
	harness.expectTrue(std::abs(frameDifference) <= static_cast<int>(impulseBufferFrames),
		"the limited response is within one whole buffer of 0.25 seconds");
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseProgressCanStop)
{
	const std::wstring config = writeConfig(harness, L"impulse-stop.txt", "Preamp: -6 dB\n");
	eapo::bench::ImpulseRequest request = impulseRequest(config);
	unsigned calls = 0;
	request.progress = [&](double progress) {
		++calls;
		harness.expectTrue(progress >= 0.0 && progress <= 1.0,
			"impulse progress stays in the documented range");
		return false;
	};
	const eapo::bench::ImpulseResult result = eapo::bench::measureImpulseResponse(request);
	harness.expectTrue(result.loaded, "the stopped impulse run loaded its configuration");
	harness.expectTrue(result.stopped, "returning false stops the impulse measurement");
	harness.expectEqual(calls, 1u, "the impulse measurement stops after its first callback");
}
