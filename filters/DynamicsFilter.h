/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "engine/IFilterFactory.h"
#include "DynamicsCommand.h"

#pragma AVRT_VTABLES_BEGIN
class DynamicsFilter final : public IFilter
{
public:
	explicit DynamicsFilter(const DynamicsCommand& settings) : config(settings) {}

	std::vector<std::wstring> initialize(float sampleRate, unsigned, std::vector<std::wstring> names) override
	{
		channels = names.size();
		threshold = std::pow(10.0, config.levelDb / 20.0);
		exponent = 1.0 - 1.0 / config.ratio;
		auto coefficient = [sampleRate](double ms) {
			return ms == 0 ? 1.0 : -std::expm1(-1000.0 / (sampleRate * ms));
		};
		attack = config.limiter ? 1.0 : coefficient(config.attackMs);
		release = coefficient(config.releaseMs);
		envelope = 0;
		return names;
	}

	// Silent blocks still advance the detector's release.
	void process(double** output, double** input, unsigned frameCount) override;

private:
	DynamicsCommand config;
	size_t channels = 0;
	double threshold = 1;
	double exponent = 0;
	double attack = 1;
	double release = 1;
	double envelope = 0;
};
#pragma AVRT_VTABLES_END

class DynamicsFilterFactory final : public IFilterFactory
{
public:
	LineOutcome createFilter(const std::wstring&, std::wstring& command, std::wstring& parameters) override;
};
