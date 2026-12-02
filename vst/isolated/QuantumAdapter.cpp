/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "QuantumAdapter.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace eapo::vst::isolated
{
void QuantumAdapter::prepare(unsigned inputChannels, unsigned outputChannels, unsigned quantum)
{
	if (quantum == 0 || (std::max)(inputChannels, outputChannels) >
		(std::numeric_limits<size_t>::max)() / quantum)
		throw std::invalid_argument("invalid quantum adapter geometry");
	inputStorage.assign(static_cast<size_t>(inputChannels) * quantum, 0.0);
	outputStorage.assign(static_cast<size_t>(outputChannels) * quantum, 0.0);
	inputPlanes.resize(inputChannels);
	outputPlanes.resize(outputChannels);
	for (unsigned channel = 0; channel < inputChannels; ++channel)
		inputPlanes[channel] = inputStorage.data() + static_cast<size_t>(channel) * quantum;
	for (unsigned channel = 0; channel < outputChannels; ++channel)
		outputPlanes[channel] = outputStorage.data() + static_cast<size_t>(channel) * quantum;
	blockSize = quantum;
	position = 0;
}

void QuantumAdapter::process(const double* const* input, double* const* output, unsigned frames,
	Processor processor, void* context) noexcept
{
	if (blockSize == 0)
		return;
	unsigned offset = 0;
	while (offset < frames)
	{
		const unsigned count = (std::min)(frames - offset, blockSize - position);
		for (size_t channel = 0; channel < inputPlanes.size(); ++channel)
			std::copy_n(input[channel] + offset, count,
				inputStorage.data() + channel * blockSize + position);
		for (size_t channel = 0; channel < outputPlanes.size(); ++channel)
			std::copy_n(outputPlanes[channel] + position, count, output[channel] + offset);
		offset += count;
		position += count;
		if (position == blockSize)
		{
			processor(context, inputPlanes.data(), outputPlanes.data());
			position = 0;
		}
	}
}
}
