/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>

#include "diagnostics/benchmark/MeasurementSession.h"

namespace eapo::bench
{
inline constexpr struct RecordFields
{
	const char* schema = "schema";
	const char* product = "product";
	const char* measuredAt = "measuredAt";
	const char* configuration = "configuration";
	const char* device = "device";
	const char* name = "name";
	const char* connection = "connection";
	const char* guid = "guid";
	const char* kind = "kind";
	const char* sampleRate = "sampleRate";
	const char* channels = "channels";
	const char* bufferFrames = "bufferFrames";
	const char* seconds = "seconds";
	const char* limitMs = "limitMs";
	const char* stopped = "stopped";
	const char* verdict = "verdict";
	const char* dropouts = "dropouts";
	const char* tight = "tight";
	const char* clipping = "clipping";
	const char* buffers = "buffers";
	const char* count = "count";
	const char* overLimit = "overLimit";
	const char* meanMs = "meanMs";
	const char* medianMs = "medianMs";
	const char* p95Ms = "p95Ms";
	const char* p99Ms = "p99Ms";
	const char* slowestMs = "slowestMs";
	const char* fastestMs = "fastestMs";
	const char* coreLoadPercent = "coreLoadPercent";
	const char* peakMemoryBytes = "peakMemoryBytes";
	const char* latencyFrames = "latencyFrames";
	const char* latencyFramesByChannel = "latencyFramesByChannel";
	const char* output = "output";
	const char* peakDb = "peakDb";
	const char* samplesAboveFullScale = "samplesAboveFullScale";
	const char* skippedLines = "skippedLines";
	const char* loadMs = "loadMs";
	const char* bufferMs = "bufferMs";
} recordFields;

struct RecordSubject
{
	std::wstring configPath;
	std::wstring deviceName;
	std::wstring connectionName;
	std::wstring deviceGuid;
	std::wstring deviceKind;
	unsigned sampleRate = 0;
	unsigned channels = 0;
	unsigned bufferFrames = 0;
	double seconds = 0.0;
	std::wstring productVersion;
	std::wstring measuredAtUtc;
};

// Serializes one measurement as an indented UTF-8 JSON document.
std::string recordJson(const RecordSubject& subject, const SessionResult& result);
}
