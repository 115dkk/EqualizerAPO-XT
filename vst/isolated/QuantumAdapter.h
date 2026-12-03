/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <vector>

namespace eapo::vst::isolated
{
// Reblocks planar callbacks with exactly one quantum of latency, regardless of
// callback boundaries. The processor must fill every output plane, without throwing.
class QuantumAdapter
{
public:
	using Processor = void (*)(void* context, const double* const* input, double* const* output) noexcept;
	QuantumAdapter() = default;
	QuantumAdapter(const QuantumAdapter&) = delete;
	QuantumAdapter& operator=(const QuantumAdapter&) = delete;
	void prepare(unsigned inputChannels, unsigned outputChannels, unsigned quantum);
	void process(const double* const* input, double* const* output, unsigned frames,
		Processor processor, void* context) noexcept;

private:
	unsigned blockSize = 0;
	unsigned position = 0;
	std::vector<double> inputStorage;
	std::vector<double> outputStorage;
	std::vector<const double*> inputPlanes;
	std::vector<double*> outputPlanes;
};
}
