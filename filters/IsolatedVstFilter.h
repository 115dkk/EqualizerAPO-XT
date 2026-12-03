/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include "engine/IFilter.h"
#include "VSTPluginCommand.h"

class IsolatedVstFilter final : public IFilter
{
public:
	explicit IsolatedVstFilter(VSTPluginCommand command);
	~IsolatedVstFilter() override;
	bool getInPlace() override { return false; }
	bool producesTailFromSilentInput() const override { return true; }
	static unsigned quantumFor(float sampleRate, unsigned maxFrameCount);
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) noexcept override;
	void reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const override;
	uint64_t missedBlocks() const noexcept { return misses.load(std::memory_order_relaxed); }
	// Blocks every instance in this process has sent to a worker since the
	// process started: those the worker answered and those that fell back to
	// the delayed dry signal. A diagnostic that runs a whole engine cannot
	// reach the filter instance, and the two cases sound the same.
	struct BlockTotals { uint64_t delivered = 0; uint64_t missed = 0; };
	static BlockTotals blockTotals() noexcept;

private:
	struct State;
	static void processQuantum(void* context, const double* const* input, double* const* output) noexcept;
	VSTPluginCommand command;
	unsigned channelCount = 0;
	std::atomic<uint64_t> misses{0};
	std::unique_ptr<State> state;
};
