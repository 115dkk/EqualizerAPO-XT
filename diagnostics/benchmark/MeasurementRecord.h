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
