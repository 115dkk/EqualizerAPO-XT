/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "diagnostics/benchmark/MeasurementRecord.h"

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

#include "text/WideString.h"

namespace eapo::bench
{
namespace
{
std::string jsonString(const std::wstring& value)
{
	std::wstring escaped;
	escaped.reserve(value.size() + 2);
	escaped += L'"';
	const wchar_t hex[] = L"0123456789ABCDEF";
	for (wchar_t character : value)
	{
		switch (character)
		{
		case L'"': escaped += L"\\\""; break;
		case L'\\': escaped += L"\\\\"; break;
		case L'\b': escaped += L"\\b"; break;
		case L'\f': escaped += L"\\f"; break;
		case L'\n': escaped += L"\\n"; break;
		case L'\r': escaped += L"\\r"; break;
		case L'\t': escaped += L"\\t"; break;
		default:
			if (static_cast<unsigned>(character) < 0x20)
			{
				escaped += L"\\u00";
				escaped += hex[(static_cast<unsigned>(character) >> 4) & 0x0f];
				escaped += hex[static_cast<unsigned>(character) & 0x0f];
			}
			else
				escaped += character;
			break;
		}
	}
	escaped += L'"';
	return text::toUtf8(escaped);
}

std::string number(double value)
{
	if (!std::isfinite(value))
		return "null";
	std::ostringstream stream;
	stream.imbue(std::locale::classic());
	stream << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
	return stream.str();
}

const char* boolean(bool value)
{
	return value ? "true" : "false";
}
}

std::string recordJson(const RecordSubject& subject, const SessionResult& result)
{
	const auto& f = recordFields;
	std::string json = "{\n";
	const auto field = [&json](const char* name) -> std::string& {
		return json.append("  \"").append(name).append("\": ");
	};
	const auto member = [&json, &field](const char* name) -> std::string& {
		json += "  ";
		return field(name);
	};
	field(f.schema) += "1,\n";
	field(f.product) += jsonString(subject.productVersion) + ",\n";
	field(f.measuredAt) += jsonString(subject.measuredAtUtc) + ",\n";
	field(f.configuration) += jsonString(subject.configPath) + ",\n";
	field(f.device) += "{\n";
	member(f.name) += jsonString(subject.deviceName) + ",\n";
	member(f.connection) += jsonString(subject.connectionName) + ",\n";
	member(f.guid) += jsonString(subject.deviceGuid) + ",\n";
	member(f.kind) += jsonString(subject.deviceKind) + ",\n";
	member(f.sampleRate) += std::to_string(subject.sampleRate) + ",\n";
	member(f.channels) += std::to_string(subject.channels) + ",\n";
	member(f.bufferFrames) += std::to_string(subject.bufferFrames) + "\n  },\n";
	field(f.seconds) += number(subject.seconds) + ",\n";
	field(f.limitMs) += number(result.limitSeconds * 1000.0) + ",\n";
	field(f.stopped) += std::string(boolean(result.stopped)) + ",\n";
	field(f.verdict) += "{\n";
	member(f.dropouts) += std::string(boolean(result.verdict.dropouts)) + ",\n";
	member(f.tight) += std::string(boolean(result.verdict.tight)) + ",\n";
	member(f.clipping) += std::string(boolean(result.verdict.clipping)) + "\n  },\n";
	field(f.buffers) += "{\n";
	member(f.count) += std::to_string(result.statistics.count) + ",\n";
	member(f.overLimit) += std::to_string(result.batchesOverLimit) + ",\n";
	member(f.meanMs) += number(result.statistics.mean * 1000.0) + ",\n";
	member(f.medianMs) += number(result.statistics.median * 1000.0) + ",\n";
	member(f.p95Ms) += number(result.statistics.p95 * 1000.0) + ",\n";
	member(f.p99Ms) += number(result.statistics.p99 * 1000.0) + ",\n";
	member(f.slowestMs) += number(result.statistics.max * 1000.0) + ",\n";
	member(f.fastestMs) += number(result.statistics.min * 1000.0) + "\n  },\n";
	field(f.coreLoadPercent) += number(result.coreLoad * 100.0) + ",\n";
	field(f.peakMemoryBytes) += std::to_string(result.peakMemoryBytes) + ",\n";
	field(f.latencyFrames) += std::to_string(result.latencyFrames) + ",\n";
	field(f.latencyFramesByChannel) += "[";
	for (size_t index = 0; index < result.latencyFramesByChannel.size(); ++index)
	{
		if (index != 0)
			json += ", ";
		json += std::to_string(result.latencyFramesByChannel[index]);
	}
	json += "],\n";
	field(f.output) += "{\n";
	member(f.peakDb);
	if (result.output.peak > 0.0f)
		json += number(20.0 * std::log10(result.output.peak));
	else
		json += "null";
	json += ",\n";
	member(f.samplesAboveFullScale) += std::to_string(result.output.samplesAboveFullScale) + "\n";
	json += "  },\n";
	field(f.skippedLines) += "[";
	for (size_t index = 0; index < result.skippedLines.size(); ++index)
	{
		if (index != 0)
			json += ", ";
		json += jsonString(describeLine(result.skippedLines[index]));
	}
	json += "],\n";
	field(f.loadMs) += number(result.loadSeconds * 1000.0) + ",\n";
	field(f.bufferMs) += "[";
	for (size_t index = 0; index < result.run.batchSeconds.size(); ++index)
	{
		if (index != 0)
			json += ", ";
		json += number(result.run.batchSeconds[index] * 1000.0);
	}
	json += "]\n";
	json += "}\n";
	return json;
}
}
