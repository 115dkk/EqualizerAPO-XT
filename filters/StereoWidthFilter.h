/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include "audio/ChannelPairs.h"
#include "engine/IFilter.h"
#include "filters/EffectCommands.h"
#include "filters/effects/ParallelTone.h"

#pragma AVRT_VTABLES_BEGIN
class StereoWidthFilter final : public IFilter
{
public:
	explicit StereoWidthFilter(const StereoWidthCommand& settings);
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;
	void reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const override;
	bool producesTailFromSilentInput() const override { return aboveHz > 0.0; }

private:
	struct PairState
	{
		audio::ChannelPair pair;
		effects::Section highPass;
	};
	double sideGain, aboveHz;
	std::vector<PairState> states;
};
#pragma AVRT_VTABLES_END
