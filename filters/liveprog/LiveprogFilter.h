/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "engine/IFilter.h"
#include "services/security/ConfigFileReference.h"

// Runs an EEL script (the "liveprog" script family) as a filter. The script's
// @init section compiles and runs once at initialize(); its @sample section
// runs once per frame, reading the input samples from the registered spl0..
// splN variables and writing the processed samples back. The srate variable
// carries the device sample rate.
//
// A script that cannot be read or compiled does not fail the load at that
// point: the filter runs neutral (a plain per-channel copy) and reports the
// reason through reportLoadFailure, the same leniency a convolution applies
// to an impulse response that vanished after the configuration was accepted.
class LiveprogFilter : public IFilter
{
public:
	// The upper bound on registered spl variables, also the count of channels
	// a script can address; further channels pass through untouched.
	static constexpr unsigned MAX_CHANNELS = 64;

	LiveprogFilter(std::wstring scriptPath, JudgedPath judged, std::wstring command,
		std::vector<std::pair<std::wstring, double>> parameterValues,
		std::function<void(const std::wstring&)> reportLoadFailure);
	~LiveprogFilter();

	bool getInPlace() override { return true; }
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;

	const std::wstring& getScriptPath() const { return scriptPath; }
	const std::vector<std::pair<std::wstring, double>>& getParameterValues() const { return parameterValues; }
	bool isCompiled() const { return compiled; }

private:
	void unload();
	bool compile(float sampleRate, unsigned channelCount);
	// Rewrites each parameter's assignment in the section text to the value
	// from the config line, so the script body the VM sees is final.
	void applyParameters(std::wstring& code) const;

	std::wstring scriptPath;
	JudgedPath judged;
	std::wstring command;
	std::vector<std::pair<std::wstring, double>> parameterValues;
	std::function<void(const std::wstring&)> reportLoadFailure;

	void* vm = nullptr;
	void* codeInit = nullptr;
	void* codeProcess = nullptr;
	std::vector<float*> splVars;
	float* srateVar = nullptr;

	unsigned channelCount = 0;
	// The actual stream width, known before any compilation is attempted, so
	// an uncompilable script still passes the audio through untouched.
	unsigned ioChannels = 0;
	bool compiled = false;
};
