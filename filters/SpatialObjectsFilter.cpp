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

unsigned SpatialObjectsFilter::prepareRate(float sampleRate, unsigned maxFrameCount, unsigned channels)
{
	converter_ = {};
	deviceRate_ = 0;
	maxDeviceFrames_ = maxFrameCount;
	if (sampleRate == objectRate)
	{
		deviceRate_ = objectRate;
		return maxFrameCount;
	}
	// supports() requires whole Hz and bounds the rate by objectRate * maxPhases.
	if (!eapo::asio::RateConverter::supports(objectRate, sampleRate))
		return 0;
	const auto rate = static_cast<unsigned>(sampleRate);
	const uint64_t objectMax = (uint64_t(maxFrameCount) * objectRate + rate - 1) / rate;
	if (!objectMax || objectMax > maxFramesPerBlock)
		return 0;
	try
	{
		converter_.prepare(channels, objectRate, rate, static_cast<unsigned>(objectMax));
	}
	catch (...)
	{
		// Leave the objects with Windows if the conversion cannot be prepared.
		return 0;
	}
	deviceRate_ = rate;
	return static_cast<unsigned>(objectMax);
}

std::vector<std::wstring> SpatialObjectsFilter::resultingChannels(const std::vector<std::wstring>& /*channelNames*/) const
{
	// In-place outputs address the live planes by exact name, even outside
	// the selection. In particular, do not collapse SL and RL via aliases.
	const SpeakerLayout layout(command_.speakers);
	std::vector<std::wstring> outputs;
	outputs.reserve(layout.size());
	for (size_t c = 0; c < layout.size(); ++c)
		outputs.push_back(layout[c].name);
	return outputs;
}

std::vector<std::wstring> SpatialObjectsFilter::initialize(float sampleRate, unsigned maxFrameCount,
	std::vector<std::wstring> channelNames)
{
	// Before the speakers move into the layout below.
	std::vector<std::wstring> outputs = resultingChannels(channelNames);
	const SpeakerLayout layout(std::move(command_.speakers));
	const auto* feed = engine_ ? engine_->getObjectFeed() : nullptr;
	ObjectMixerOptions options;
	options.maxFrames = prepareRate(sampleRate, maxFrameCount, static_cast<unsigned>(layout.size()));
	options.maxStreams = feed ? feed->streamCount() : ObjectCaptureOptions{}.maxStreams;
	options.sampleRate = objectRate;
	options.lowFrequencyStrength = command_.lowFrequency;
	options.bedGain = std::pow(10.0, (command_.gainDb + command_.bedDb) / 20.0);
	options.objectGain = std::pow(10.0, (command_.gainDb + command_.objectsDb) / 20.0);
	mixer_.emplace(layout, options);
	tail_ = 0;
	tailLength_ = command_.lowFrequency > 0.0 ? LowFrequencyNormalizer::taps - 1 : 0;
	generations_.resize(options.maxStreams);
	scratch_.resize(layout.size() * options.maxFrames);
	planes_.resize(layout.size());
	devicePlanes_.resize(converter_.channels());
	if (!devicePlanes_.empty())
	{
		tailLength_ += converter_.tapsPerPhase() - 1;
		deviceScratch_.resize(layout.size() * maxFrameCount);
	}
	for (size_t c = 0; c < layout.size(); ++c)
	{
		if (options.maxFrames)
			planes_[c] = scratch_.data() + c * options.maxFrames;
		if (!devicePlanes_.empty())
			devicePlanes_[c] = deviceScratch_.data() + c * maxFrameCount;
	}
	return outputs;
}

SpatialObjectsFilter::Counters SpatialObjectsFilter::counters() const noexcept
{
	return {mixedBlocks_.load(std::memory_order_relaxed), formatMismatch_.load(std::memory_order_relaxed),
		lostCleared_.load(std::memory_order_relaxed),
		{unpositioned_.load(std::memory_order_relaxed), unroutedStatic_.load(std::memory_order_relaxed)}};
}

#pragma AVRT_CODE_BEGIN
unsigned SpatialObjectsFilter::objectFramesFor(unsigned frameCount) const noexcept
{
	if (!deviceRate_ || frameCount > maxDeviceFrames_)
		return 0;
	if (deviceRate_ == objectRate)
		return frameCount;
	// Only accept whole periods. Each ends at phase zero, so a later
	// callback never has to pick up a fraction of this block.
	const uint64_t scaled = uint64_t(frameCount) * objectRate;
	if (scaled % deviceRate_)
		return 0;
	const auto frames = static_cast<unsigned>(scaled / deviceRate_);
	return converter_.outputFramesFor(frames) == frameCount ? frames : 0;
}

void SpatialObjectsFilter::process(double** output, double**, unsigned frameCount)
{
	if (!frameCount)
		return;
	const unsigned objectFrames = objectFramesFor(frameCount);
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
			if (!objectFrames || block.frames != objectFrames)
			{
				feed->noteFormatMismatch(i, block.frames, frameCount);
				formatMismatch_.fetch_add(1, std::memory_order_relaxed);
				if (block.sourceCleared)
					lostCleared_.fetch_add(1, std::memory_order_relaxed);
				continue;
			}
			feed->grant(i, objectFrames);
			if (!block.sourceCleared)
				continue;
			if (!mixed)
				mixer_->beginBlock(objectFrames);
			if (mixer_->addStream(i, block.objects, block.properties, block.samples,
				view.positions, feed->renderDirections(i)))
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
		tail_ = tailLength_;
	}
	else
	{
		if (!tail_)
			return;
		if (!objectFrames)
		{
			// Do not replay either FIR's history when exact periods resume.
			tail_ = 0;
			converter_.reset();
			if (command_.lowFrequency > 0.0)
				for (unsigned i = 0; i < generations_.size(); ++i)
					mixer_->resetStream(i);
			return;
		}
		mixer_->beginBlock(objectFrames);
		tail_ -= (std::min)(tail_, objectFrames);
	}
	if (tail_ && feed)
		feed->notePendingTail();
	mixer_->endBlock(planes_.data());
	auto* mixedPlanes = planes_.data();
	if (!devicePlanes_.empty())
	{
		converter_.process(planes_.data(), objectFrames, devicePlanes_.data());
		mixedPlanes = devicePlanes_.data();
	}
	for (size_t c = 0; c < planes_.size(); ++c)
		for (unsigned f = 0; f < frameCount; ++f)
			output[c][f] += mixedPlanes[c][f];
}
#pragma AVRT_CODE_END
