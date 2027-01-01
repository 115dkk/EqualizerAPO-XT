/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "diagnostics/benchmark/ImpulseResponse.h"
#include "audio/io/SndfileRAII.h"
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

namespace
{
// The temporary files of a save: "<path>.<anything><suffix>" beside path. A
// file named exactly "<path><suffix>" is not one of them.
bool hasTemporary(const std::wstring& path, const std::wstring& suffix)
{
	const std::filesystem::path wav(path);
	const std::wstring prefix = wav.filename().native() + L".";
	std::error_code error;
	for (const auto& entry : std::filesystem::directory_iterator(wav.parent_path(), error))
	{
		const std::wstring name = entry.path().filename().native();
		if (name.size() > prefix.size() + suffix.size() && name.compare(0, prefix.size(), prefix) == 0
			&& name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
			return true;
	}
	return false;
}

void expectNoScratch(test::Harness& harness, const std::wstring& path)
{
	harness.expectFalse(hasTemporary(path, L".measuring"), "the scratch file was removed");
	harness.expectFalse(hasTemporary(path, L".saving"), "the unfinished WAV was removed");
}

std::string fileBytes(const std::wstring& path)
{
	std::ifstream file(std::filesystem::path(path), std::ios::binary);
	return std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Files a person or another save left beside the destination under the names
// the save once used are not this save's to touch.
void expectBystanders(test::Harness& harness, const std::wstring& path)
{
	harness.expectEqual(fileBytes(path + L".measuring"), std::string("stale"), "a file named like the old scratch file is untouched");
	harness.expectEqual(fileBytes(path + L".saving"), std::string("stale"), "a file named like the old unfinished WAV is untouched");
}

void expectOriginal(test::Harness& harness, const std::wstring& path)
{
	expectNoScratch(harness, path);
	harness.expectEqual(fileBytes(path), std::string("original"), "the previous destination survived byte for byte");
}

void checkStreamedResponse(test::Harness& harness, const std::string& config, bool mixes)
{
	const auto request = impulseRequest(writeConfig(harness, L"impulse-stream.txt", config), 0.5);
	const auto measured = eapo::bench::measureImpulseResponse(request);
	harness.require(measured.loaded && measured.mixesChannels == mixes, "the reference response has the intended layout");
	const std::wstring path = writeConfig(harness, L"impulse-stream.wav", "original");
	writeConfig(harness, L"impulse-stream.wav.measuring", "stale");
	writeConfig(harness, L"impulse-stream.wav.saving", "stale");
	const auto saved = eapo::bench::saveImpulseResponse(request, path);
	harness.require(saved.saved && saved.loaded, "a complete file replaces the old WAV beside files of the old scratch names");
	expectNoScratch(harness, path);
	expectBystanders(harness, path);
	harness.expectEqual(saved.frames, measured.frames, "saved and measured lengths agree");
	harness.expectEqual(saved.fileChannels, mixes ? 4u : 2u, "the WAV has the requested channel layout");
	harness.expectEqual(saved.mixesChannels, measured.mixesChannels, "mixing agrees with the reference");
	harness.expectEqual(saved.reachedLimit, measured.reachedLimit, "the quiet-window verdict agrees");
	harness.expect(eapo::bench::reproductionLines(saved, L"stream.wav", {L"L", L"R"})
		== eapo::bench::reproductionLines(measured, L"stream.wav", {L"L", L"R"}), "both results give the same playback lines");
	SF_INFO info = {};
	sndfile::Handle file(sf_wchar_open(path.c_str(), SFM_READ, &info));
	harness.require(file != nullptr, "libsndfile reopens the streamed WAV");
	harness.expectEqual(info.format, SF_FORMAT_WAV | SF_FORMAT_FLOAT, "the saved WAV contains float samples");
	harness.expectEqual(info.samplerate, static_cast<int>(impulseSampleRate), "the saved WAV has the engine rate");
	harness.requireEqual(info.channels, static_cast<int>(saved.fileChannels), "the WAV header names the file channels");
	harness.requireEqual(info.frames, static_cast<sf_count_t>(saved.frames), "the WAV header names the frame count");
	std::vector<float> samples(static_cast<size_t>(saved.frames) * saved.fileChannels);
	harness.requireEqual(sf_readf_float(file.get(), samples.data(), info.frames), info.frames, "all WAV samples can be read");
	harness.expect(samples == (mixes ? measured.matrix : eapo::bench::straightResponse(measured)),
		"every saved sample matches the in-memory response");
}
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseStreamsStraightAndMixedWavs)
{
	checkStreamedResponse(harness, "Channel: R\nPreamp: -6 dB\nDelay: 125 ms\n", false);
	checkStreamedResponse(harness, "Copy: R=R+0.25*L L=L+0.5*R\nChannel: R\nDelay: 400 ms\n", true);
	checkStreamedResponse(harness, "Copy: L=0*L R=0*R\n", false);
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseCleansUpWhenEitherFileRunsOutOfSpace)
{
	const auto config = writeConfig(harness, L"impulse-space.txt", "Delay: 400 ms\n");
	const auto path = writeConfig(harness, L"impulse-space.wav", "original");
	writeConfig(harness, L"impulse-space.wav.measuring", "stale");
	writeConfig(harness, L"impulse-space.wav.saving", "stale");
	auto request = impulseRequest(config, 0.5);
	constexpr unsigned long long scratchBytes = impulseSampleRate / 2 * impulseChannels * impulseChannels * sizeof(float);
	double lastProgress = 0.0;
	request.progress = [&](double progress) { lastProgress = progress; return true; };
	request.scratchByteLimit = scratchBytes - 1;
	const auto rendering = eapo::bench::saveImpulseResponse(request, path);
	harness.expect(rendering.diskFull && !rendering.saved && rendering.writeError.empty(), "scratch ran out of space");
	harness.expect(lastProgress > 0.0 && lastProgress < 0.9, "scratch ran out during rendering");
	harness.expect(rendering.requiredBytes > scratchBytes, "the estimate includes both files");
	expectOriginal(harness, path);
	expectBystanders(harness, path);

	request.scratchByteLimit = scratchBytes + 50000;
	const auto assembling = eapo::bench::saveImpulseResponse(request, path);
	harness.expect(assembling.diskFull && !assembling.saved && assembling.writeError.empty(), "the WAV ran out of space");
	harness.expect(lastProgress > 0.95 && lastProgress < 1.0, "the disk filled after the first WAV chunk");
	harness.require(assembling.requiredBytes > request.scratchByteLimit, "the exact requirement includes the unfinished WAV");
	expectOriginal(harness, path);
	expectBystanders(harness, path);

	request.scratchByteLimit = assembling.requiredBytes;
	const auto retry = eapo::bench::saveImpulseResponse(request, path);
	harness.require(retry.saved, "the reported number of bytes suffices");
	harness.expectEqual(assembling.requiredBytes, scratchBytes + std::filesystem::file_size(path),
		"the requirement includes the exact libsndfile header");
	harness.expectEqual(lastProgress, 1.0, "a completed save reached the end of the progress bar");
	expectNoScratch(harness, path);
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseEstimatesLargeScratchIn64Bits)
{
	const auto config = writeConfig(harness, L"impulse-wide.txt", "Preamp: -6 dB\n");
	const auto path = writeConfig(harness, L"impulse-wide.wav", "original");
	auto request = impulseRequest(config, 60.0);
	request.setup.inputChannelCount = 32;
	request.setup.realChannelCount = 32;
	request.setup.outputChannelCount = 32;
	request.setup.sampleRate = 96000;
	request.scratchByteLimit = 1; // Never write the 22 GiB scratch file.
	const auto result = eapo::bench::saveImpulseResponse(request, path);
	constexpr unsigned long long scratchBytes = 32ull * 32 * 96000 * 60 * sizeof(float);
	harness.expect(result.diskFull && result.requiredBytes >= scratchBytes + eapo::bench::maximumPlayableSamples() * sizeof(float),
		"large measurements report the full scratch plus a playable output instead of a memory refusal");
	expectOriginal(harness, path);
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseCleansUpWhenStoppedOrInterrupted)
{
	const auto config = writeConfig(harness, L"impulse-interrupt.txt", "Delay: 400 ms\n");
	const auto path = writeConfig(harness, L"impulse-interrupt.wav", "original");
	auto request = impulseRequest(config, 0.5);
	for (const double stopAfter : {0.2, 0.91, 0.96, 1.0})
	{
		bool sawWav = false;
		request.progress = [&](double progress) {
			if (progress < stopAfter)
				return true;
			sawWav = hasTemporary(path, L".saving");
			return false;
		};
		const auto stopped = eapo::bench::saveImpulseResponse(request, path);
		harness.expect(stopped.stopped && !stopped.saved && !stopped.diskFull, "a stop cancels the save");
		harness.expectEqual(sawWav, stopAfter > 0.95, "only assembly created the unfinished WAV");
		expectOriginal(harness, path);
	}
	request.progress = [](double progress) {
		if (progress > 0.96)
			throw std::runtime_error("stop assembly");
		return true;
	};
	bool caught = false;
	try
	{
		eapo::bench::saveImpulseResponse(request, path);
	}
	catch (const std::runtime_error&)
	{
		caught = true;
	}
	harness.expect(caught, "the callback exception propagated after cleanup");
	expectOriginal(harness, path);
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseDistinguishesBadPathAndSetupFailure)
{
	const auto config = writeConfig(harness, L"impulse-bad-path.txt", "Preamp: -6 dB\n");
	const auto missing = testFilePath(L"not-a-directory\\response.wav");
	const auto bad = eapo::bench::saveImpulseResponse(impulseRequest(config, 0.1), missing);
	harness.expect(!bad.saved && !bad.diskFull && !bad.writeError.empty(), "a missing folder is not a disk shortage");
	expectNoScratch(harness, missing);
	const auto path = writeConfig(harness, L"impulse-failure.wav", "original");
	auto request = impulseRequest(config, 0.1);
	request.commands = testConfigCommands();
	bool changed = false;
	request.progress = [&](double) {
		if (!changed)
		{
			writeConfig(harness, L"impulse-bad-path.txt", "EapoTestThrowOnSetup: now\n");
			changed = true;
		}
		return true;
	};
	const auto failed = eapo::bench::saveImpulseResponse(request, path);
	harness.expect(changed && !failed.saved && !failed.loaded && !failed.loadError.empty(),
		"setup failure on the second input cancels the save after the first input wrote to scratch");
	expectOriginal(harness, path);
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseRefusesToReplaceItsConfigurationOrAFolder)
{
	const std::string text = "Preamp: -6 dB\n";
	const auto config = writeConfig(harness, L"impulse-self.txt", text);
	const auto request = impulseRequest(config, 0.1);
	// The same file under another spelling, and as the engine was given it.
	const size_t nameAt = config.find_last_of(L"\\/") + 1;
	std::wstring otherCase = config;
	std::transform(otherCase.begin() + nameAt, otherCase.end(), otherCase.begin() + nameAt,
		[](wchar_t character) { return static_cast<wchar_t>(towupper(character)); });
	const std::wstring throughDot = config.substr(0, nameAt) + L".\\" + config.substr(nameAt);
	for (const std::wstring& destination : {config, otherCase, throughDot})
	{
		const auto refused = eapo::bench::saveImpulseResponse(request, destination);
		harness.expect(!refused.saved && !refused.diskFull && !refused.writeError.empty(),
			"saving onto the configuration is refused as a write error");
		harness.expectEqual(fileBytes(config), text, "the configuration is intact");
		expectNoScratch(harness, config);
	}

	const std::wstring folder = testSubdirectory(L"impulse-folder.wav");
	const auto refused = eapo::bench::saveImpulseResponse(request, folder);
	harness.expect(!refused.saved && !refused.diskFull && !refused.writeError.empty(), "a folder is refused as a write error");
	harness.expect(std::filesystem::is_directory(std::filesystem::path(folder)) && std::filesystem::is_empty(std::filesystem::path(folder)),
		"the folder is still there and empty");
	expectNoScratch(harness, folder);
}

TEST_CASE(EngineOrchestrationTests, testImpulseResponseKeepsSkippedStatementsAcrossIncludes)
{
	const auto inner = writeConfig(harness, L"impulse-inner.txt", " \tDelay:   never  \t\n");
	const auto root = writeConfig(harness, L"impulse-root.txt", "Include: impulse-inner.txt\n  Delay: soon \n");
	const auto request = impulseRequest(root, 0.1);
	const auto measured = eapo::bench::measureImpulseResponse(request);
	const auto saved = eapo::bench::saveImpulseResponse(request, testFilePath(L"impulse-skipped.wav"));
	harness.require(measured.loaded && saved.saved, "both impulse measurements use the remaining lines");
	for (const auto* notes : {&measured.skippedLines, &saved.skippedLines})
	{
		harness.requireEqual(notes->size(), size_t{2}, "each line is reported once, not per input");
		harness.expect((*notes)[0].file == inner && (*notes)[0].statement == L"Delay:   never", "the included line keeps its inner spaces");
		harness.expect((*notes)[1].file == root && (*notes)[1].statement == L"Delay: soon", "the parent text resumes after the include");
	}
}
