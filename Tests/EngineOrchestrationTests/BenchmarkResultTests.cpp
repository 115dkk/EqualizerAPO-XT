/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "diagnostics/benchmark/MeasurementRecord.h"
#include "diagnostics/benchmark/ProcessMemory.h"
#include "diagnostics/benchmark/Verdict.h"
#include "EngineOrchestrationTestSupport.h"

namespace
{
struct VerdictCase
{
	const char* name = "";
	std::vector<double> batches;
	double limit = 0.0;
	size_t clips = 0;
	bool dropouts = false;
	bool tight = false;
	bool clipping = false;
};
}

TEST_CASE(EngineOrchestrationTests, testBenchmarkVerdictJudgesIndependentFacts)
{
	const double justAboveEighty = 0.8000000000000002;
	const std::vector<VerdictCase> cases = {
		{"half budget", {0.5}, 1.0, 0, false, false, false},
		{"exactly eighty percent", {0.8}, 1.0, 0, false, false, false},
		{"above eighty percent", {justAboveEighty}, 1.0, 0, false, true, false},
		{"one over budget", {0.5, 1.01}, 1.0, 0, true, false, false},
		{"clipping alone", {0.5}, 1.0, 1, false, false, true},
		{"clipping and dropout", {1.01}, 1.0, 2, true, false, true},
	};
	for (const VerdictCase& item : cases)
	{
		const size_t over = eapo::bench::countBatchesOver(item.batches, item.limit);
		const eapo::bench::BatchStatistics statistics = eapo::bench::summarizeBatches(item.batches);
		eapo::bench::OutputLevel output;
		output.samplesAboveFullScale = item.clips;
		const eapo::bench::Verdict verdict = eapo::bench::judge({statistics, over, item.limit, output});
		harness.expectEqual(over, item.dropouts ? size_t{1} : size_t{0},
			std::string(item.name) + " has the expected over-budget count");
		harness.expectEqual(verdict.dropouts, item.dropouts,
			std::string(item.name) + " has the expected dropout fact");
		harness.expectEqual(verdict.tight, item.tight,
			std::string(item.name) + " has the expected tight-timing fact");
		harness.expectEqual(verdict.clipping, item.clipping,
			std::string(item.name) + " has the expected clipping fact");
	}
}

TEST_CASE(EngineOrchestrationTests, testBenchmarkProcessPrivateBytesTracksCommittedAllocation)
{
	const unsigned long long before = eapo::bench::processPrivateBytes();
	harness.require(before != 0, "the operating system reports process private bytes");
	constexpr size_t allocationBytes = size_t{64} * 1024 * 1024;
	std::vector<unsigned char> allocation(allocationBytes);
	for (size_t offset = 0; offset < allocation.size(); offset += 4096)
		allocation[offset] = static_cast<unsigned char>((offset / 4096) % 251 + 1);
	allocation.back() = 1;
	const unsigned long long after = eapo::bench::processPrivateBytes();
	harness.expectTrue(after >= before + 32ull * 1024 * 1024,
		"touching 64 MiB raises private bytes by at least 32 MiB");
	harness.expectEqual(allocation.front(), static_cast<unsigned char>(1),
		"the committed allocation remains live through the measurement");
	std::vector<unsigned char>().swap(allocation);
}

TEST_CASE(EngineOrchestrationTests, testBenchmarkMeasurementRecordHasStableJsonShape)
{
	eapo::bench::RecordSubject subject;
	subject.configPath = L"C:\\";
	subject.configPath += static_cast<wchar_t>(0xD55C);
	subject.configPath += L"\"config.txt";
	subject.deviceName = L"Device";
	subject.connectionName = L"Speakers";
	subject.deviceGuid = L"{guid}";
	subject.deviceKind = L"endpoint";
	subject.sampleRate = 48000;
	subject.channels = 2;
	subject.bufferFrames = 480;
	subject.seconds = 0.02;
	subject.productVersion = L"2.99.0";
	subject.measuredAtUtc = L"2026-12-12T03:04:05Z";

	eapo::bench::SessionResult result;
	result.limitSeconds = 0.01;
	result.statistics = {2, 0.001, 0.001, 0.0015, 0.001, 0.001, 0.002};
	result.batchesOverLimit = 0;
	result.coreLoad = 0.15;
	result.peakMemoryBytes = 123456;
	result.latencyFrames = 12;
	result.latencyFramesByChannel = {12, 10};
	result.output = {};
	result.loadSeconds = 0.003;
	result.run.batchSeconds = {0.001, 0.002};

	const std::string json = eapo::bench::recordJson(subject, result);
	harness.expectTrue(json.starts_with("{\n  \"schema\": 1,"),
		"the document starts with the schema key and two-space indentation");
	harness.expectTrue(json.ends_with("}\n"), "the document ends with one newline");

	const std::vector<std::string> orderedKeys = {
		"\"schema\"", "\"product\"", "\"measuredAt\"", "\"configuration\"",
		"\"device\"", "\"seconds\"", "\"limitMs\"", "\"stopped\"",
		"\"verdict\"", "\"buffers\"", "\"coreLoadPercent\"", "\"peakMemoryBytes\"",
		"\"latencyFrames\"", "\"latencyFramesByChannel\"", "\"output\"",
		"\"loadMs\"", "\"bufferMs\""
	};
	size_t previous = 0;
	for (const std::string& key : orderedKeys)
	{
		const size_t position = json.find(key, previous);
		harness.require(position != std::string::npos, "every required top-level key is present in order");
		previous = position + key.size();
	}

	std::string escapedPath = "  \"configuration\": \"C:\\\\";
	escapedPath += "\xED\x95\x9C";
	escapedPath += "\\\"config.txt\"";
	harness.expectTrue(json.find(escapedPath) != std::string::npos,
		"quotes and backslashes are escaped while the Korean code point stays UTF-8");
	harness.expectTrue(json.find("\"peakDb\": null") != std::string::npos,
		"silence writes a null peak level");

	const size_t arrayKey = json.find("\"bufferMs\": [");
	harness.require(arrayKey != std::string::npos, "the per-buffer array is present");
	const size_t arrayStart = json.find('[', arrayKey);
	const size_t arrayEnd = json.find(']', arrayStart);
	harness.require(arrayEnd != std::string::npos, "the per-buffer array is closed");
	const std::string array = json.substr(arrayStart + 1, arrayEnd - arrayStart - 1);
	const size_t entries = array.empty() ? 0 : 1 + static_cast<size_t>(std::count(array.cbegin(), array.cend(), ','));
	harness.expectEqual(entries, result.run.batchSeconds.size(),
		"the per-buffer array has one entry for every measured batch");
}
