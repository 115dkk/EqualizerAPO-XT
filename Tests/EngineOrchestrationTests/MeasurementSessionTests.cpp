/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <string>
#include <vector>

#include "diagnostics/benchmark/MeasurementSession.h"
#include "EngineOrchestrationTestSupport.h"

namespace
{
constexpr unsigned sessionSampleRate = 48000;
constexpr unsigned sessionChannels = 2;
constexpr unsigned sessionBufferFrames = 480;

eapo::bench::SessionRequest sessionRequest(const std::wstring& configPath)
{
	eapo::bench::SessionRequest request;
	request.setup = testEngineSetup(sessionSampleRate, sessionChannels, sessionChannels,
		sessionBufferFrames, configPath);
	request.setup.host = EngineHost::Benchmark;
	request.setup.manageProcessorMinimum = false;
	request.setup.efficiencyCoreProcessing = false;
	request.bufferFrames = sessionBufferFrames;
	request.seconds = 0.3;
	return request;
}
}

TEST_CASE(EngineOrchestrationTests, testMeasurementSessionMeasuresGainAndClipping)
{
	const std::wstring attenuatedConfig = writeConfig(harness,
		L"measurement-session-minus-six.txt", "Preamp: -6 dB\n");
	const eapo::bench::SessionResult attenuated = eapo::bench::runSession(sessionRequest(attenuatedConfig));
	harness.require(attenuated.loaded, "the -6 dB configuration loads");
	harness.expectEqual(attenuated.run.batchSeconds.size(), size_t{30},
		"a 0.3 second run contains thirty 10 ms batches");
	harness.expectEqual(attenuated.statistics.count, size_t{30},
		"batch statistics count every measured batch");
	harness.expectNear(attenuated.limitSeconds, 0.01, 1e-12,
		"the buffer limit is 480 frames at 48 kHz");
	harness.expectTrue(attenuated.coreLoad > 0.0, "the paced run reports nonzero busy time");
	harness.expectEqual(attenuated.latencyFrames, 0u, "a preamp adds no fixed latency");
	harness.expectTrue(attenuated.output.peak > 0.49f && attenuated.output.peak < 0.51f,
		"a full-scale sweep through -6 dB peaks near 0.501");
	harness.expectFalse(attenuated.verdict.clipping, "the attenuated sweep does not clip");

	const std::wstring boostedConfig = writeConfig(harness,
		L"measurement-session-plus-six.txt", "Preamp: 6 dB\n");
	const eapo::bench::SessionResult boosted = eapo::bench::runSession(sessionRequest(boostedConfig));
	harness.require(boosted.loaded, "the +6 dB configuration loads");
	harness.expectTrue(boosted.verdict.clipping, "the boosted full-scale sweep exceeds full scale");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementSessionNamesTheLinesTheEngineLeftOut)
{
	// A missing impulse response and a mistyped delay: playback leaves both
	// out, and a measurement that said nothing would call the rest the whole.
	const std::wstring config = writeConfig(harness, L"session-skipped.txt",
		"Preamp: -6 dB\nConvolution: no-such-file.wav\nDelay: soon\n");
	eapo::bench::SessionRequest request;
	request.setup = testEngineSetup(48000, 2, 2, 480, config);
	request.setup.host = EngineHost::Benchmark;
	request.setup.manageProcessorMinimum = false;
	request.setup.efficiencyCoreProcessing = false;
	request.bufferFrames = 480;
	request.seconds = 0.05;
	const eapo::bench::SessionResult result = eapo::bench::runSession(request);
	harness.require(result.loaded, "a configuration with unusable lines still loads");
	harness.requireEqual(result.skippedLines.size(), size_t{2}, "both unusable lines are named");
	harness.expectEqual(result.skippedLines[0].line, 2, "the missing file's line is located");
	harness.expectEqual(result.skippedLines[1].line, 3, "and the mistyped delay's");
	harness.expectTrue(eapo::bench::describeLine(result.skippedLines[0]).find(L"(line 2 of session-skipped.txt)") != std::wstring::npos,
		"the description carries the file and the line");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementSessionKeepsOriginalStatementsAcrossIncludes)
{
	const auto inner = writeConfig(harness, L"session-inner.txt", " \tDelay:   later \t\n");
	const auto root = writeConfig(harness, L"session-root.txt",
		"Include: session-inner.txt\n  If: 1  \nPreamp: -6 dB\n");
	auto request = sessionRequest(root);
	request.seconds = 0.05;
	const auto measured = eapo::bench::runSession(request);
	harness.require(measured.loaded, "the configuration loads despite the skipped lines");
	harness.requireEqual(measured.skippedLines.size(), size_t{2}, "the malformed delay and unclosed If were reported");
	harness.expect(measured.skippedLines[0].file == inner && measured.skippedLines[0].statement == L"Delay:   later",
		"the engine's included line is trimmed only at its ends");
	harness.expect(measured.skippedLines[1].file == root && measured.skippedLines[1].statement == L"If: 1",
		"the error reported at end of file keeps the opening If's text");

	const auto failure = writeConfig(harness, L"session-failure.txt", "  EapoTestThrowOnSetup: now \t\n");
	auto failing = sessionRequest(failure);
	failing.commands = testConfigCommands();
	const auto failed = eapo::bench::runSession(failing);
	harness.expect(!failed.loaded && failed.loadFailure.statement == L"EapoTestThrowOnSetup: now",
		"the setup failure also carries the trimmed line");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementSessionMeasuresASendLine)
{
	// Standing in for a playback endpoint, with a ring name of its own, the
	// session runs the Send line as the APO does: the line is used, and its
	// compensation delay is part of the delay the window shows.
	const std::wstring config = writeConfig(harness, L"session-send.txt",
		"Send: {77777777-7777-7777-7777-777777777777} L=L Compensate=true Latency=960samples\n");
	eapo::bench::SessionRequest request;
	request.setup = testEngineSetup(48000, 2, 2, 480, config);
	request.setup.host = EngineHost::Benchmark;
	request.setup.manageProcessorMinimum = false;
	request.setup.efficiencyCoreProcessing = false;
	request.setup.deviceGuid = L"{66666666-6666-6666-6666-666666666666}";
	request.setup.sendNamePrefix = L"Local\\EAPO.SessionSend." + std::to_wstring(GetCurrentProcessId()) + L".Send.";
	request.bufferFrames = 480;
	request.seconds = 0.2;
	request.setup.sharedModeEndpoint = true;
	const eapo::bench::SessionResult measured = eapo::bench::runSession(request);
	harness.require(measured.loaded, "the Send configuration loads");
	harness.expectTrue(measured.skippedLines.empty(), "the Send line is used, not left out");
	harness.expectEqual(measured.latencyFrames, 960u, "its compensation delay is measured");

	// A plain benchmark host (the console program) leaves Send inactive, as before.
	request.setup.sharedModeEndpoint = false;
	const eapo::bench::SessionResult plain = eapo::bench::runSession(request);
	harness.expectTrue(plain.skippedLines.empty(), "an inactive Send is not an error");
	harness.expectEqual(plain.latencyFrames, 0u, "and adds no delay");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementSessionFollowsTheEndpointsDitherRule)
{
	// Dither: auto leaves 16-bit shared-mode output alone in the APO, so
	// output over full scale stays over. A measurement that dithered there
	// would clamp it and miss the clipping.
	const std::wstring config = writeConfig(harness, L"session-dither.txt", "Preamp: 6 dB\nDither: TPDF auto\n");
	eapo::bench::SessionRequest request;
	request.setup = testEngineSetup(48000, 2, 2, 480, config);
	request.setup.host = EngineHost::Benchmark;
	request.setup.manageProcessorMinimum = false;
	request.setup.efficiencyCoreProcessing = false;
	request.setup.outputPcmBits = 16;
	request.bufferFrames = 480;
	request.seconds = 0.2;
	request.setup.sharedModeEndpoint = true;
	const eapo::bench::SessionResult asEndpoint = eapo::bench::runSession(request);
	harness.require(asEndpoint.loaded, "the dither configuration loads");
	harness.expectTrue(asEndpoint.verdict.clipping, "standing in for the endpoint, the output is not clamped");
	request.setup.sharedModeEndpoint = false;
	const eapo::bench::SessionResult plain = eapo::bench::runSession(request);
	harness.expectFalse(plain.verdict.clipping, "without the endpoint's rule the dither clamps the output");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementSessionRejectsMissingConfiguration)
{
	const std::wstring missing = testFilePath(L"measurement-session-does-not-exist.txt");
	const eapo::bench::SessionResult result = eapo::bench::runSession(sessionRequest(missing));
	harness.expectFalse(result.loaded, "a missing requested configuration is not measured as an empty one");
	harness.expectFalse(result.loadError.empty(), "a missing requested configuration has an engine read message");
	harness.expectEqual(result.run.batchSeconds.size(), size_t{0},
		"a missing configuration produces no batch timings");
}

TEST_CASE(EngineOrchestrationTests, testMeasurementSessionProgressStopsAfterFiveBatches)
{
	const std::wstring config = writeConfig(harness,
		L"measurement-session-progress.txt", "Preamp: -6 dB\n");
	eapo::bench::SessionRequest request = sessionRequest(config);
	std::vector<eapo::bench::SessionProgress> calls;
	request.progress = [&](const eapo::bench::SessionProgress& progress) {
		calls.push_back(progress);
		return progress.stage == eapo::bench::SessionProgress::Stage::Loading
			|| progress.batchesDone != 5;
	};
	const eapo::bench::SessionResult result = eapo::bench::runSession(request);
	harness.require(!calls.empty(), "the session reports progress before loading");
	harness.expectEqual(static_cast<int>(calls.front().stage),
		static_cast<int>(eapo::bench::SessionProgress::Stage::Loading),
		"the first progress call announces loading");
	harness.expectTrue(result.loaded, "the stopped run loaded its configuration");
	harness.expectTrue(result.stopped, "returning false at batch five stops the run");
	harness.expectEqual(result.run.batchSeconds.size(), size_t{5},
		"the stopped run retains its five completed batches");
	harness.expectEqual(result.statistics.count, size_t{5},
		"the stopped run summarizes its five completed batches");
	harness.expectFalse(result.verdict.dropouts, "a stopped run leaves the dropout verdict default");
	harness.expectFalse(result.verdict.tight, "a stopped run leaves the tight verdict default");
	harness.expectFalse(result.verdict.clipping, "a stopped run leaves the clipping verdict default");
}
