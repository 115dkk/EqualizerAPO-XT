/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <memory>
#include <string>

#include "services/security/ConfigFileReference.h"
#include "IrCache.h"
#include "runtime/concurrency/FanOutGovernor.h"
#include "runtime/concurrency/RealtimeFanOut.h"

class ConvolverBank;
class FilterEngine;

struct ImpulseResponseFilterSetup
{
	JudgedPath file;
	bool ignoreTrailingSilence = true;
	bool parallelConvolution = true;
	std::function<void(const std::wstring&)> reportLoadFailure;
};

bool prepareImpulseResponseFilter(
	FilterEngine* engine,
	const std::wstring& configPath,
	const std::wstring& writtenPath,
	const std::wstring& command,
	ImpulseResponseFilterSetup& setup,
	std::wstring& problem);

class ImpulseResponseConvolver
{
public:
	struct Loaded
	{
		const IrCacheEntry* entry = nullptr;
		std::wstring displayPath;

		explicit operator bool() const {return entry != nullptr;}
	};

	ImpulseResponseConvolver(JudgedPath filename, bool ignoreTrailingSilence,
		bool parallelConvolution,
		std::function<void(const std::wstring&)> reportLoadFailure);

	Loaded load(double sampleRate);
	void armFanOut(ConvolverBank& bank, unsigned unitCount, unsigned irFrames,
		bool& parallelWork, eapo::rt::FanOut::Lease& fanOutLease,
		eapo::rt::FanOutGovernor& fanOutGovernor);
	void cleanup(ConvolverBank& bank, bool& parallelWork,
		eapo::rt::FanOut::Lease& fanOutLease,
		eapo::rt::FanOutGovernor& fanOutGovernor);

private:
	JudgedPath filename;
	std::function<void(const std::wstring&)> reportLoadFailure;
	bool ignoreTrailingSilence;
	bool parallelConvolution;
	std::shared_ptr<const IrCacheEntry> irEntry;
};
