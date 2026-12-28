/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "engine/IFilter.h"
#include "filters/effects/EffectDesign.h"

#pragma AVRT_VTABLES_BEGIN
class ToneEffectFilter final : public IFilter
{
public:
	explicit ToneEffectFilter(const effects::ToneCommand& settings);
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;

private:
	effects::ToneCommand command;
	effects::ParallelTone tone;
};
#pragma AVRT_VTABLES_END
