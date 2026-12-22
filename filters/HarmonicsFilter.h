/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from DDALKKAK EQ (engine/core/Vital), Copyright (C) 2026 tetomikubobim.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "engine/IFilter.h"
#include "filters/EffectCommands.h"
#include "filters/effects/HarmonicsProcessor.h"

#pragma AVRT_VTABLES_BEGIN
class HarmonicsFilter final : public IFilter
{
public:
	explicit HarmonicsFilter(const HarmonicsCommand& settings);
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;

private:
	HarmonicsCommand command;
	effects::HarmonicsProcessor processor;
};
#pragma AVRT_VTABLES_END
