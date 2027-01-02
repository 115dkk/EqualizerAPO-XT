/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "spatial/ObjectFeed.h"

#include <cmath>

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

	void ObjectFeed::notePositions(StreamBlock& view) noexcept
	{
		for (uint32_t k = 0; k < maxObjectsPerBlock; ++k)
		{
			ObjectPosition& held = view.positions[k];
			if (k >= view.block.objects)
			{
				held.flags = 0;
				continue;
			}
			const ObjectRecord record = decodeObjectRecord(&view.block.properties[k * objectRecordBytes]);
			constexpr auto fresh = static_cast<uint32_t>(ObjectFlag::Fresh);
			constexpr auto valid = static_cast<uint32_t>(ObjectFlag::PositionValid);
			constexpr auto ends = static_cast<uint32_t>(ObjectFlag::Ends);
			if (record.identity != held.identity || (record.flags & fresh))
				held.flags = 0;
			held.identity = record.identity;
			if ((record.flags & valid) && std::isfinite(record.x) && std::isfinite(record.y) && std::isfinite(record.z))
				held = {record.identity, valid | (record.flags & static_cast<uint32_t>(ObjectFlag::RoomPosition)),
					record.x, record.y, record.z, held.revision + 1};
			if (record.flags & ends)
				held.flags = 0;
		}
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
			if (view.present)
				notePositions(view);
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
				if (view.present)
					notePositions(view);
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
				for (ObjectPosition& held : view.positions)
					held.flags = 0;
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
