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
	std::string json;
	json += "{\n";
	json += "  \"schema\": 1,\n";
	json += "  \"product\": " + jsonString(subject.productVersion) + ",\n";
	json += "  \"measuredAt\": " + jsonString(subject.measuredAtUtc) + ",\n";
	json += "  \"configuration\": " + jsonString(subject.configPath) + ",\n";
	json += "  \"device\": {\n";
	json += "    \"name\": " + jsonString(subject.deviceName) + ",\n";
	json += "    \"connection\": " + jsonString(subject.connectionName) + ",\n";
	json += "    \"guid\": " + jsonString(subject.deviceGuid) + ",\n";
	json += "    \"kind\": " + jsonString(subject.deviceKind) + ",\n";
	json += "    \"sampleRate\": " + std::to_string(subject.sampleRate) + ",\n";
	json += "    \"channels\": " + std::to_string(subject.channels) + ",\n";
	json += "    \"bufferFrames\": " + std::to_string(subject.bufferFrames) + "\n";
	json += "  },\n";
	json += "  \"seconds\": " + number(subject.seconds) + ",\n";
	json += "  \"limitMs\": " + number(result.limitSeconds * 1000.0) + ",\n";
	json += "  \"stopped\": " + std::string(boolean(result.stopped)) + ",\n";
	json += "  \"verdict\": {\n";
	json += "    \"dropouts\": " + std::string(boolean(result.verdict.dropouts)) + ",\n";
	json += "    \"tight\": " + std::string(boolean(result.verdict.tight)) + ",\n";
	json += "    \"clipping\": " + std::string(boolean(result.verdict.clipping)) + "\n";
	json += "  },\n";
	json += "  \"buffers\": {\n";
	json += "    \"count\": " + std::to_string(result.statistics.count) + ",\n";
	json += "    \"overLimit\": " + std::to_string(result.batchesOverLimit) + ",\n";
	json += "    \"meanMs\": " + number(result.statistics.mean * 1000.0) + ",\n";
	json += "    \"medianMs\": " + number(result.statistics.median * 1000.0) + ",\n";
	json += "    \"p95Ms\": " + number(result.statistics.p95 * 1000.0) + ",\n";
	json += "    \"p99Ms\": " + number(result.statistics.p99 * 1000.0) + ",\n";
	json += "    \"slowestMs\": " + number(result.statistics.max * 1000.0) + ",\n";
	json += "    \"fastestMs\": " + number(result.statistics.min * 1000.0) + "\n";
	json += "  },\n";
	json += "  \"coreLoadPercent\": " + number(result.coreLoad * 100.0) + ",\n";
	json += "  \"peakMemoryBytes\": " + std::to_string(result.peakMemoryBytes) + ",\n";
	json += "  \"latencyFrames\": " + std::to_string(result.latencyFrames) + ",\n";
	json += "  \"latencyFramesByChannel\": [";
	for (size_t index = 0; index < result.latencyFramesByChannel.size(); ++index)
	{
		if (index != 0)
			json += ", ";
		json += std::to_string(result.latencyFramesByChannel[index]);
	}
	json += "],\n";
	json += "  \"output\": {\n";
	json += "    \"peakDb\": ";
	if (result.output.peak > 0.0f)
		json += number(20.0 * std::log10(result.output.peak));
	else
		json += "null";
	json += ",\n";
	json += "    \"samplesAboveFullScale\": " + std::to_string(result.output.samplesAboveFullScale) + "\n";
	json += "  },\n";
	json += "  \"skippedLines\": [";
	for (size_t index = 0; index < result.skippedLines.size(); ++index)
	{
		if (index != 0)
			json += ", ";
		json += jsonString(describeLine(result.skippedLines[index]));
	}
	json += "],\n";
	json += "  \"loadMs\": " + number(result.loadSeconds * 1000.0) + ",\n";
	json += "  \"bufferMs\": [";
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
