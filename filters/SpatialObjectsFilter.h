/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <atomic>
#include <optional>

#include "asio/RateConverter.h"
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
	std::vector<std::wstring> resultingChannels(const std::vector<std::wstring>& channelNames) const override;
	void process(double** output, double** input, unsigned frameCount) override;

	struct Counters
	{
		uint64_t mixedBlocks = 0, formatMismatch = 0, lostCleared = 0;
		eapo::spatial::ObjectMixer::Counters mixer;
	};
	Counters counters() const noexcept;
	// Conversion delays only the added objects, not the channels passing through.
	double objectDelaySeconds() const noexcept {return converter_.delaySeconds();}

private:
	// Windows delivers spatial sound objects at this rate.
	static constexpr unsigned objectRate = 48000;
	unsigned prepareRate(float sampleRate, unsigned maxFrameCount, unsigned channels);
	unsigned objectFramesFor(unsigned frameCount) const noexcept;

	FilterEngine* engine_;
	SpatialObjectsCommand command_;
	std::optional<eapo::spatial::ObjectMixer> mixer_;
	eapo::asio::RateConverter converter_;
	std::vector<double> deviceScratch_;
	std::vector<double*> devicePlanes_;
	std::vector<double> scratch_;
	std::vector<double*> planes_;
	std::vector<uint32_t> generations_;
	unsigned deviceRate_ = 0; // Zero: unsupported. At objectRate the mixer writes directly.
	unsigned maxDeviceFrames_ = 0;
	unsigned tailLength_ = 0, tail_ = 0; // Object frames.
	std::atomic<uint64_t> mixedBlocks_{0}, formatMismatch_{0}, lostCleared_{0};
	std::atomic<uint64_t> unpositioned_{0}, unroutedStatic_{0};
};
#pragma AVRT_VTABLES_END
