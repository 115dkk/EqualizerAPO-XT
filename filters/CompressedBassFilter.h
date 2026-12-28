/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "engine/IFilter.h"
#include "filters/EffectCommands.h"
#include "filters/effects/BassCompressor.h"

// BassShape with its compressor on. Without one the line is a ToneEffectFilter.
#pragma AVRT_VTABLES_BEGIN
class CompressedBassFilter final : public IFilter
{
public:
	explicit CompressedBassFilter(const BassShapeCommand& settings);
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;

private:
	BassShapeCommand command;
	effects::BassCompressor bass;
};
#pragma AVRT_VTABLES_END
