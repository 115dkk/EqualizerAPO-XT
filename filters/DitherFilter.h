/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <vector>

#include "engine/IFilter.h"
#include "filters/DitherCommand.h"
#include "filters/dither/DitherKernels.h"

#pragma AVRT_VTABLES_BEGIN
class DitherFilter : public IFilter
{
public:
	DitherFilter(DitherAlgorithm algorithm, unsigned depth,
		unsigned outputChannelCount);
	~DitherFilter() override = default;

	bool getAllChannels() override {return true;}
	bool producesTailFromSilentInput() const override {return false;}
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;

private:
	void processChannel(unsigned channel, double* output, const double* input,
		unsigned frameCount);

	DitherAlgorithm algorithm_ = DitherAlgorithm::Off;
	unsigned depth_ = 0;
	unsigned requestedOutputChannelCount_ = 0;
	unsigned processedChannelCount_ = 0;
	unsigned totalChannelCount_ = 0;
	std::vector<dither::TpdfDitherKernel> tpdfKernels_;
	std::vector<dither::NjadDitherKernel> njadKernels_;
	std::vector<dither::NaturalizeDitherKernel> naturalizeKernels_;
};
#pragma AVRT_VTABLES_END
