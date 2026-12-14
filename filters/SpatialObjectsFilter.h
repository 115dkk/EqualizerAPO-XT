/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <atomic>
#include <optional>

#include "engine/IFilter.h"
#include "filters/SpatialObjectsCommand.h"
#include "spatial/ObjectMixer.h"

class FilterEngine;

#pragma AVRT_VTABLES_BEGIN
class SpatialObjectsFilter : public IFilter
{
public:
	SpatialObjectsFilter(FilterEngine* engine, SpatialObjectsCommand command);
	bool getAllChannels() override {return true;}
	bool producesTailFromSilentInput() const override {return true;}
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;
	void reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const override;

	struct Counters
	{
		uint64_t mixedBlocks = 0, formatMismatch = 0, lostCleared = 0;
		eapo::spatial::ObjectMixer::Counters mixer;
	};
	Counters counters() const noexcept;

private:
	FilterEngine* engine_;
	SpatialObjectsCommand command_;
	std::optional<eapo::spatial::ObjectMixer> mixer_;
	std::vector<double> scratch_;
	std::vector<double*> planes_;
	std::vector<uint32_t> generations_;
	bool supportedRate_ = false;
	unsigned tail_ = 0;
	std::atomic<uint64_t> mixedBlocks_{0}, formatMismatch_{0}, lostCleared_{0};
	std::atomic<uint64_t> unpositioned_{0}, unroutedStatic_{0};
};
#pragma AVRT_VTABLES_END
