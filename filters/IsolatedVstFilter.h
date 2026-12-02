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

private:
	struct State;
	static void processQuantum(void* context, const double* const* input, double* const* output) noexcept;
	VSTPluginCommand command;
	unsigned channelCount = 0;
	std::atomic<uint64_t> misses{0};
	std::unique_ptr<State> state;
};
