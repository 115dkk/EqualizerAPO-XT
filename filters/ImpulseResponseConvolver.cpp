/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include <utility>

#include "engine/FilterEngine.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistrySettings.h"
#include "ConvolverBank.h"
#include "ConvolverProcess.h"
#include "ImpulseResponseConvolver.h"

bool prepareImpulseResponseFilter(
	FilterEngine* engine,
	const std::wstring& configPath,
	const std::wstring& writtenPath,
	const std::wstring& command,
	ImpulseResponseFilterSetup& setup,
	std::wstring& problem)
{
	ConfigFileReference::Target file = ConfigFileReference::target(configPath, writtenPath);
	if (!file)
	{
		problem = file.problem(L"impulse response file");
		return false;
	}
	problem = validateIrSize(file.path);
	if (!problem.empty())
		return false;

	if (engine != nullptr)
	{
		engine->watchRegistryKey(APP_REGPATH);
		setup.ignoreTrailingSilence = readIgnoreConvolutionSilence(engine->registryAccess());
		setup.parallelConvolution = readParallelConvolution(engine->registryAccess());
	}
	setup.file = std::move(file.path);
	setup.reportLoadFailure = [engine, command](const std::wstring& reason) {
		if (engine != nullptr)
			engine->reportParseError(command, reason);
	};
	return true;
}

ImpulseResponseConvolver::ImpulseResponseConvolver(
	JudgedPath filename, bool ignoreTrailingSilence, bool parallelConvolution,
	std::function<void(const std::wstring&)> reportLoadFailure)
	: filename(std::move(filename)), reportLoadFailure(std::move(reportLoadFailure)),
	  ignoreTrailingSilence(ignoreTrailingSilence), parallelConvolution(parallelConvolution)
{
}

ImpulseResponseConvolver::Loaded ImpulseResponseConvolver::load(double sampleRate)
{
	Loaded loaded;
	loaded.displayPath = filename.path();
	std::wstring failureReason;
	auto ir = loadIrCached(filename, sampleRate, ignoreTrailingSilence, &failureReason);
	filename = JudgedPath{};
	auto reporter = std::move(reportLoadFailure);
	if (!ir)
	{
		if (!failureReason.empty() && reporter)
			reporter(failureReason);
		return loaded;
	}

	irEntry = std::move(ir);
	loaded.entry = irEntry.get();
	return loaded;
}

void ImpulseResponseConvolver::armFanOut(
	ConvolverBank& bank, unsigned unitCount, unsigned irFrames,
	bool& parallelWork, eapo::rt::FanOut::Lease& fanOutLease,
	eapo::rt::FanOutGovernor& fanOutGovernor)
{
	if (bank.installed() && parallelConvolution && unitCount >= 2)
	{
		parallelWork = useConvolverFanOut(unitCount, irFrames, *bank.unit(0));
		if (parallelWork)
		{
			fanOutGovernor = {};
			fanOutLease = eapo::rt::FanOut::Lease::acquire();
		}
	}
}

void ImpulseResponseConvolver::cleanup(
	ConvolverBank& bank, bool& parallelWork,
	eapo::rt::FanOut::Lease& fanOutLease,
	eapo::rt::FanOutGovernor& fanOutGovernor)
{
	fanOutLease = {};
	fanOutGovernor = {};
	parallelWork = false;
	bank.finishAndReport();
	irEntry.reset();
}
