/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/SpatialObjectsFilter.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "engine/FilterEngine.h"
#include "spatial/ObjectFeed.h"

using namespace eapo::spatial;

SpatialObjectsFilter::SpatialObjectsFilter(FilterEngine* engine, SpatialObjectsCommand command)
	: engine_(engine), command_(std::move(command))
{
}

std::vector<std::wstring> SpatialObjectsFilter::initialize(float sampleRate, unsigned maxFrameCount,
	std::vector<std::wstring> /*channelNames*/)
{
	const SpeakerLayout layout(std::move(command_.speakers));
	const auto* feed = engine_ ? engine_->getObjectFeed() : nullptr;
	ObjectMixerOptions options;
	options.maxFrames = maxFrameCount;
	options.maxStreams = feed ? feed->streamCount() : ObjectCaptureOptions{}.maxStreams;
	options.sampleRate = sampleRate;
	options.lowFrequencyStrength = command_.lowFrequency;
	options.bedGain = std::pow(10.0, (command_.gainDb + command_.bedDb) / 20.0);
	options.objectGain = std::pow(10.0, (command_.gainDb + command_.objectsDb) / 20.0);
	mixer_.emplace(layout, options);
	supportedRate_ = sampleRate == 48000.0f;
	generations_.resize(options.maxStreams);
	scratch_.resize(layout.size() * maxFrameCount);
	planes_.resize(layout.size());
	// In-place outputs address the live planes by exact name, even outside
	// the selection. In particular, do not collapse SL and RL via aliases.
	std::vector<std::wstring> outputs;
	for (size_t c = 0; c < layout.size(); ++c)
	{
		outputs.push_back(layout[c].name);
		planes_[c] = scratch_.data() + c * maxFrameCount;
	}
	return outputs;
}

void SpatialObjectsFilter::reportLatency(const std::vector<unsigned>&, std::vector<unsigned>& output) const
{
	if (const unsigned delay = mixer_->latencyFrames())
		for (unsigned& value : output)
			value = (std::max)(value, delay);
}

SpatialObjectsFilter::Counters SpatialObjectsFilter::counters() const noexcept
{
	return {mixedBlocks_.load(std::memory_order_relaxed), formatMismatch_.load(std::memory_order_relaxed),
		lostCleared_.load(std::memory_order_relaxed),
		{unpositioned_.load(std::memory_order_relaxed), unroutedStatic_.load(std::memory_order_relaxed)}};
}

#pragma AVRT_CODE_BEGIN
void SpatialObjectsFilter::process(double** output, double**, unsigned frameCount)
{
	if (!frameCount)
		return;
	auto* feed = engine_ ? engine_->getObjectFeed() : nullptr;
	bool mixed = false;
	if (feed)
	{
		for (unsigned i = 0; i < feed->streamCount() && i < generations_.size(); ++i)
		{
			const auto& view = feed->stream(i);
			if (!view.present)
				continue;
			if (view.generation != generations_[i])
			{
				mixer_->resetStream(i);
				generations_[i] = view.generation;
			}
			const auto& block = view.block;
			if (!supportedRate_ || block.frames != frameCount)
			{
				feed->noteFormatMismatch(i);
				formatMismatch_.fetch_add(1, std::memory_order_relaxed);
				if (block.sourceCleared)
					lostCleared_.fetch_add(1, std::memory_order_relaxed);
				continue;
			}
			feed->grant(i);
			if (!block.sourceCleared)
				continue;
			if (!mixed)
				mixer_->beginBlock(frameCount);
			if (mixer_->addStream(i, block.objects, block.properties, block.samples))
			{
				feed->noteRendered(i);
				mixed = true;
			}
		}
	}
	if (mixed)
	{
		mixedBlocks_.fetch_add(1, std::memory_order_relaxed);
		const auto counts = mixer_->counters();
		unpositioned_.store(counts.unpositioned, std::memory_order_relaxed);
		unroutedStatic_.store(counts.unroutedStatic, std::memory_order_relaxed);
		if (mixer_->latencyFrames())
			tail_ = LowFrequencyNormalizer::taps - 1;
	}
	else
	{
		if (!tail_)
			return;
		mixer_->beginBlock(frameCount);
		tail_ -= (std::min)(tail_, frameCount);
	}
	if (tail_ && feed)
		feed->notePendingTail();
	mixer_->endBlock(planes_.data());
	for (size_t c = 0; c < planes_.size(); ++c)
		for (unsigned f = 0; f < frameCount; ++f)
			output[c][f] += planes_[c][f];
}
#pragma AVRT_CODE_END
