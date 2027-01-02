/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "spatial/ObjectCapture.h"

namespace eapo::spatial
{
	class ObjectFeed
	{
	public:
		static constexpr unsigned idlePeriods = 100;
		static constexpr unsigned maxBacklog = 2;
		static constexpr unsigned clearAhead = 2;

		explicit ObjectFeed(ObjectCapture& capture);
		// Single consumer. Views remain valid for all renderers until the next advance.
		void advance() noexcept;
		// A new consumer must not inherit a snapshot or a previous grant.
		void resetConsumer() noexcept;
		struct StreamBlock
		{
			bool present = false;
			bool bound = false, underrun = false;
			bool rendered = false, formatMismatch = false;
			uint32_t generation = 0;
			ObjectCapture::Block block;
			// An object reports its position when it changes. The feed sees every
			// block, also those left to Windows or dropped, and outlives the
			// mixers, so a new configuration's mixer finds the position here.
			std::array<ObjectPosition, maxObjectsPerBlock> positions{};
			// Right, front, up, as the mixer plays each dynamic object of a
			// rendered block. Zero for one without a direction.
			std::array<std::array<double, 3>, maxObjectsPerBlock> directions{};
		};
		unsigned streamCount() const noexcept {return static_cast<unsigned>(streams_.size());}
		const StreamBlock& stream(unsigned index) const noexcept {return streams_[index].view;}
		auto& renderDirections(unsigned index) noexcept {return streams_[index].view.directions;}
		void grant(unsigned stream, uint32_t frames = 0) noexcept;
		// Both configurations in a crossfade report the same view. Latch each
		// outcome until advance so the publisher counts that block only once.
		void noteRendered(unsigned index) noexcept {streams_[index].view.rendered = true;}
		void noteFormatMismatch(unsigned index) noexcept {streams_[index].view.formatMismatch = true;}
		void noteFormatMismatch(unsigned index, uint32_t objectFrames, uint32_t deviceFrames) noexcept
		{
			noteFormatMismatch(index);
			lastObjectFrames_.store(objectFrames, std::memory_order_relaxed);
			lastDeviceFrames_.store(deviceFrames, std::memory_order_relaxed);
		}
		struct Mismatch
		{
			uint32_t objectFrames = 0, deviceFrames = 0;
		};
		// Read after the last callback and before giving up the feed.
		Mismatch lastMismatch() const noexcept
		{
			return {lastObjectFrames_.load(std::memory_order_relaxed), lastDeviceFrames_.load(std::memory_order_relaxed)};
		}
		// The APO also needs to inspect a silent buffer while a normalizer
		// or converter drains, even in a period without a new object block.
		void notePendingTail() noexcept {pendingTail_ = true;}
		bool mayAddAudio() const noexcept {return mayAddAudio_;}

		struct Counters
		{
			uint64_t advances = 0, exposed = 0, underruns = 0, dropped = 0, released = 0, lateCleared = 0;
		};
		Counters counters() const noexcept;

	private:
		static void notePositions(StreamBlock& view) noexcept;
		struct Stream
		{
			StreamBlock view;
			unsigned idle = 0;
			bool delivered = false;
		};
		ObjectCapture& capture_;
		std::vector<Stream> streams_;
		bool mayAddAudio_ = false, pendingTail_ = false;
		std::atomic<uint32_t> lastObjectFrames_{0}, lastDeviceFrames_{0};
		std::atomic<uint64_t> advances_{0}, exposed_{0}, underruns_{0}, dropped_{0}, released_{0}, lateCleared_{0};
	};
}
