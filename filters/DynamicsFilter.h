/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>
#include <vector>

#include "engine/IFilterFactory.h"
#include "DynamicsCommand.h"

// One gain for all selected channels, from the loudest of them, so a peak on
// one side does not move the stereo image. It looks at the sample it is about
// to write and at none after it, so it adds no delay.
#pragma AVRT_VTABLES_BEGIN
class DynamicsFilter final : public IFilter
{
public:
	explicit DynamicsFilter(const DynamicsCommand& settings) : config(settings) {}

	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount, std::vector<std::wstring> channelNames) override;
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
