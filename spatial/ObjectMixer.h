/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <span>
#include <vector>

#include "spatial/LowFrequencyNormalizer.h"
#include "spatial/ObjectPacket.h"
#include "spatial/VbapTable.h"

namespace eapo::spatial
{
	struct ObjectMixerOptions
	{
		double lowFrequencyStrength = 0.5;
		double sampleRate = 48000.0;
		double gain = 1.0; // Linear, all objects.
		double bedGain = 1.0; // Static objects.
		double objectGain = 1.0; // Dynamic objects.
		bool applyObjectGain = false; // Also apply the record's gain.
		bool ramp = true;
		unsigned maxStreams = 24;
		unsigned maxFrames = maxFramesPerBlock;
	};

	class ObjectMixer
	{
	public:
		ObjectMixer(const SpeakerLayout& layout, const ObjectMixerOptions& options);
		size_t channelCount() const noexcept;
		unsigned latencyFrames() const noexcept;
		static std::array<double, 3> roomDirection(double x, double y, double z,
			double frontAnchor, double rearAnchor) noexcept;

		// Begin once with 1..maxFrames, add each contributing stream once,
		// then end the block. All streams share the same frame count.
		void beginBlock(unsigned frames) noexcept;
		// One 32-byte record and one plane of float samples per object.
		// Rejects invalid indices, duplicate streams, null pointers and counts
		// outside 1..maxObjectsPerBlock without changing the mix.
		bool addStream(unsigned stream, uint32_t objects, const uint8_t* properties, const float* planar,
			std::span<const ObjectPosition> positions = {}, std::span<std::array<double, 3>> directions = {}) noexcept;
		// Overwrites output[channel][0..frames) for every layout channel.
		void endBlock(double* const* output) noexcept;
		// Forget slots and filter histories for one stream or all of them.
		void resetStream(unsigned stream) noexcept;
		void reset() noexcept;
		struct Counters
		{
			uint64_t unpositioned = 0;
			uint64_t unroutedStatic = 0;
		};
		Counters counters() const noexcept;

	private:
		using Gains = std::array<std::array<double, SpeakerLayout::maxSpeakers>, 3>;
		struct Slot
		{
			bool used = false;
			uint32_t identity = 0;
			uint32_t type = 0;
			uint32_t revision = 0;
			bool positioned = false;
			std::array<double, 3> direction{};
			Gains previous{};
		};
		struct Stream
		{
			explicit Stream(const LowFrequencyNormalizer& initial);
			LowFrequencyNormalizer normalizer;
			std::vector<Slot> objectSlots;
			bool added = false;
			unsigned tail = 0;
		};
		struct Route
		{
			size_t first = SpeakerLayout::npos;
			size_t second = SpeakerLayout::npos;
			double gain = 1.0;
		};

		void addDynamic(Slot& slot, const ObjectRecord& record, const float* pcm, double gain,
			bool fresh, bool silent, const LowFrequencyNormalizer& normalizer) noexcept;
		void addStatic(uint32_t type, const float* pcm, double gain) noexcept;
		void mix(size_t bus, size_t channel, const float* pcm, double from, double to) noexcept;
		void flush(Stream& stream) noexcept;

		ObjectMixerOptions options_;
		size_t channels_;
		VbapTable table_;
		double frontAnchor_ = 30.0;
		double rearAnchor_ = 150.0;
		std::array<Route, 18> routes_{};
		std::vector<Stream> streams_;
		// Reuse the three planar buses across streams. Only the histories
		// are stream-specific, so resetting one does not cut off another.
		std::array<std::vector<double>, 3> buses_;
		std::array<std::array<bool, SpeakerLayout::maxSpeakers>, 3> used_{};
		std::vector<double> output_;
		unsigned latency_ = 0;
		unsigned frames_ = 0;
		Counters counters_;
	};
}
