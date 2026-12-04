/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <cstdint>
#include <memory>

#include "engine/IFilter.h"
#include "VSTPluginCommand.h"

class WineHostVstFilter final : public IFilter
{
public:
	explicit WineHostVstFilter(VSTPluginCommand command);
	~WineHostVstFilter() override;
	bool getInPlace() override { return false; }
	bool producesTailFromSilentInput() const override { return true; }
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) noexcept override;
	void reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const override;
	struct BlockTotals
	{
		uint64_t delivered;
		uint64_t missed;
		uint64_t deadLinks;
		uint64_t instances;
		uint64_t latencyChanges;
	};
	static BlockTotals blockTotals() noexcept;

private:
	struct State;
	static void processQuantum(void* context, const double* const* input, double* const* output) noexcept;
	VSTPluginCommand command;
	unsigned channelCount = 0;
	std::unique_ptr<State> state;
};
