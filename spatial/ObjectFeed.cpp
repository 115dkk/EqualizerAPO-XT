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
		recent_ = 0;
		for (unsigned i = 0; i < streamCount(); ++i)
		{
			const auto generation = streams_[i].view.generation;
			streams_[i] = {};
			streams_[i].view.generation = generation + 1;
			// Another endpoint may have kept the tap installed between owners.
			for (size_t remaining = capture_.queued(i); remaining; --remaining)
				capture_.pop(i);
		}
	}

	void ObjectFeed::advance() noexcept
	{
		advances_.fetch_add(1, std::memory_order_relaxed);
		if (recent_)
			--recent_;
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
			if (!capture_.bound(i))
				continue;
			const size_t queued = capture_.queued(i);
			if (queued > maxBacklog)
			{
				for (size_t j = maxBacklog; j < queued; ++j)
					capture_.pop(i);
				dropped_.fetch_add(queued - maxBacklog, std::memory_order_relaxed);
			}
			if (capture_.peek(i, view.block))
			{
				view.present = true;
				state.idle = 0;
				state.delivered = true;
				exposed_.fetch_add(1, std::memory_order_relaxed);
				continue;
			}
			if (state.delivered)
				underruns_.fetch_add(1, std::memory_order_relaxed);
			if (state.idle < idlePeriods)
				++state.idle;
			if (state.idle == idlePeriods && capture_.release(i, true))
			{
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
			released_.load(std::memory_order_relaxed)};
	}
}
#endif
