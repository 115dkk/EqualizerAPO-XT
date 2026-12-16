/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "spatial/ObjectFeed.h"

#ifdef _WIN32
namespace eapo::spatial
{
	ObjectFeed::ObjectFeed(ObjectCapture& capture)
		: capture_(capture), streams_(capture.maxStreams())
	{
	}

	void ObjectFeed::resetConsumer() noexcept
	{
		capture_.resetConsumer();
		mayAddAudio_ = pendingTail_ = false;
		lastObjectFrames_.store(0, std::memory_order_relaxed);
		lastDeviceFrames_.store(0, std::memory_order_relaxed);
		for (unsigned i = 0; i < streamCount(); ++i)
		{
			const auto generation = streams_[i].view.generation;
			streams_[i] = {};
			streams_[i].view.generation = generation + 1;
		}
	}

	void ObjectFeed::grant(unsigned stream, uint32_t frames) noexcept
	{
		capture_.grantClear(stream, clearAhead, frames);
	}

	void ObjectFeed::advance() noexcept
	{
		advances_.fetch_add(1, std::memory_order_relaxed);
		mayAddAudio_ = pendingTail_;
		pendingTail_ = false;
		for (unsigned i = 0; i < streamCount(); ++i)
		{
			Stream& state = streams_[i];
			auto& view = state.view;
			if (view.present)
			{
				capture_.pop(i);
				view.present = false;
				view.block = {};
			}
			view.rendered = view.formatMismatch = view.underrun = false;
			view.bound = capture_.bound(i);
			if (!view.bound)
				continue;
			const size_t queued = capture_.queued(i);
			size_t dropped = 0;
			view.present = capture_.peek(i, view.block);
			while (view.present && queued > maxBacklog + dropped)
			{
				if (view.block.sourceCleared)
				{
					// The system no longer has these samples. Preserve FIFO order.
					lateCleared_.fetch_add(1, std::memory_order_relaxed);
					break;
				}
				capture_.pop(i);
				++dropped;
				view.present = capture_.peek(i, view.block);
			}
			if (dropped)
				dropped_.fetch_add(dropped, std::memory_order_relaxed);
			if (view.present)
			{
				mayAddAudio_ |= view.block.sourceCleared;
				state.idle = 0;
				state.delivered = true;
				exposed_.fetch_add(1, std::memory_order_relaxed);
				continue;
			}
			view.underrun = state.delivered;
			if (view.underrun)
				underruns_.fetch_add(1, std::memory_order_relaxed);
			if (state.idle < idlePeriods)
				++state.idle;
			if (state.idle == idlePeriods && capture_.release(i, true))
			{
				view.bound = false;
				++view.generation;
				state.idle = 0;
				state.delivered = false;
				released_.fetch_add(1, std::memory_order_relaxed);
			}
		}
	}

	ObjectFeed::Counters ObjectFeed::counters() const noexcept
	{
		return {advances_.load(std::memory_order_relaxed), exposed_.load(std::memory_order_relaxed),
			underruns_.load(std::memory_order_relaxed), dropped_.load(std::memory_order_relaxed),
			released_.load(std::memory_order_relaxed), lateCleared_.load(std::memory_order_relaxed)};
	}
}
#else
void eapo::spatial::ObjectFeed::grant(unsigned, uint32_t) noexcept {}
#endif
