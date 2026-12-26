/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "filters/DitherFilter.h"
#include "audio/SilenceLevel.h"

#include <algorithm>
#include <cstdint>

namespace
{
constexpr std::uint32_t kFirstChannelSeed = 0x6d2b79f5U;
constexpr std::uint32_t kChannelSeedStep = 0x9e3779b9U;

std::uint32_t seedForChannel(unsigned channel) noexcept
{
	return kFirstChannelSeed + kChannelSeedStep * channel;
}

bool isDigitalSilence(const double* samples, unsigned frameCount) noexcept
{
	return std::all_of(samples, samples + frameCount,
		[](double sample) {return sample == 0.0;});
}
}

DitherFilter::DitherFilter(DitherAlgorithm algorithm, unsigned depth,
	unsigned outputChannelCount)
	: algorithm_(algorithm), depth_(depth),
	requestedOutputChannelCount_(outputChannelCount)
{
}

std::vector<std::wstring> DitherFilter::initialize(float sampleRate,
	unsigned maxFrameCount, std::vector<std::wstring> channelNames)
{
	(void)sampleRate;
	(void)maxFrameCount;
	totalChannelCount_ = static_cast<unsigned>(channelNames.size());
	processedChannelCount_ = (std::min)(requestedOutputChannelCount_,
		totalChannelCount_);

	tpdfKernels_.clear();
	njadKernels_.clear();
	naturalizeKernels_.clear();
	if (algorithm_ == DitherAlgorithm::Tpdf)
	{
		tpdfKernels_.reserve(processedChannelCount_);
		for (unsigned channel = 0; channel < processedChannelCount_; ++channel)
			tpdfKernels_.emplace_back(depth_, seedForChannel(channel));
	}
	else if (algorithm_ == DitherAlgorithm::Njad)
	{
		njadKernels_.reserve(processedChannelCount_);
		for (unsigned channel = 0; channel < processedChannelCount_; ++channel)
			njadKernels_.emplace_back(depth_, seedForChannel(channel));
	}
	else if (algorithm_ == DitherAlgorithm::Naturalize)
	{
		naturalizeKernels_.reserve(processedChannelCount_);
		for (unsigned channel = 0; channel < processedChannelCount_; ++channel)
			naturalizeKernels_.emplace_back(depth_, seedForChannel(channel));
	}
	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void DitherFilter::processChannel(unsigned channel, double* output,
	const double* input, unsigned frameCount)
{
	// An interface with many outputs is mostly channels nothing plays on. Zero
	// already sits on every PCM step, so dither would only put noise on them,
	// at the cost of a channel that carries sound. Only exact zeros count: the
	// -120 dBFS rule of process() would cut a quiet passage here while the
	// other channels still play.
	if (isDigitalSilence(input, frameCount))
	{
		std::fill_n(output, frameCount, 0.0);
		if (algorithm_ == DitherAlgorithm::Njad)
			njadKernels_[channel].resetErrorFeedback();
		return;
	}

	if (algorithm_ == DitherAlgorithm::Tpdf)
		tpdfKernels_[channel].process(output, input, frameCount);
	else if (algorithm_ == DitherAlgorithm::Njad)
		njadKernels_[channel].process(output, input, frameCount);
	else if (algorithm_ == DitherAlgorithm::Naturalize)
		naturalizeKernels_[channel].process(output, input, frameCount);
	else if (output != input)
		std::copy_n(input, frameCount, output);
}

void DitherFilter::process(double** output, double** input, unsigned frameCount)
{
	bool silent = processedChannelCount_ != 0;
	for (unsigned channel = 0; channel < processedChannelCount_ && silent; ++channel)
		silent = !audio::audible(input[channel], frameCount);

	if (silent)
	{
		// Sixteen-bit dither peaks near -87 dBFS, above the tail beacon's
		// -120 dBFS audible level. Exact zero lets the playback tail keepalive
		// finish and lets Windows use its silent-buffer path.
		for (unsigned channel = 0; channel < processedChannelCount_; ++channel)
			std::fill_n(output[channel], frameCount, 0.0);
		for (dither::NjadDitherKernel& kernel : njadKernels_)
			kernel.resetErrorFeedback();
	}
	else
	{
		for (unsigned channel = 0; channel < processedChannelCount_; ++channel)
			processChannel(channel, output[channel], input[channel], frameCount);
	}

	// Device channels come first. Virtual channels after them pass through.
	// In-place routing normally aliases these pointers; copy only when needed.
	for (unsigned channel = processedChannelCount_;
		channel < totalChannelCount_; ++channel)
	{
		if (output[channel] != input[channel])
			std::copy_n(input[channel], frameCount, output[channel]);
	}
}
#pragma AVRT_CODE_END
