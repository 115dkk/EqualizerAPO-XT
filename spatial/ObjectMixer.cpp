/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"

#include "spatial/ObjectMixer.h"

#include "audio/AudioObjectBeds.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace eapo::spatial
{
	namespace
	{
		bool hasFlag(const ObjectRecord& record, ObjectFlag flag) noexcept
		{
			return (record.flags & static_cast<uint32_t>(flag)) != 0;
		}
	}

	ObjectMixer::Stream::Stream(const LowFrequencyNormalizer& initial)
		: normalizer(initial), objectSlots(maxObjectsPerBlock)
	{
	}

	ObjectMixer::ObjectMixer(const SpeakerLayout& layout, const ObjectMixerOptions& options)
		: options_(options), channels_(layout.size()), table_(layout)
	{
		double front = 90.0, rear = 90.0;
		for (size_t i = 0; i < channels_; ++i)
		{
			if (i == layout.lfe() || std::abs(layout[i].elevationDeg) > 15.0)
				continue;
			const double azimuth = std::abs(layout[i].azimuthDeg);
			if (azimuth > 0.0 && azimuth < front)
				front = azimuth;
			if (azimuth < 180.0 && azimuth > rear)
				rear = azimuth;
		}
		if (front < 90.0)
			frontAnchor_ = front;
		if (rear > 90.0)
			rearAnchor_ = rear;

		// Which speaker each static bit plays through is audio/AudioObjectBeds.h.
		static_assert(std::tuple_size<decltype(routes_)>::value == audio::objectbeds::lastBit + 1);
		for (const audio::objectbeds::Bed& bed : audio::objectbeds::beds)
		{
			routes_[bed.bit].first = layout.find(bed.name);
			if (routes_[bed.bit].first == SpeakerLayout::npos && !bed.alias.empty())
				routes_[bed.bit].first = layout.find(bed.alias);
		}
		for (const audio::objectbeds::Bed& bed : audio::objectbeds::beds)
		{
			Route& shared = routes_[bed.bit];
			if (bed.sharedWith == 0 || shared.first == SpeakerLayout::npos)
				continue;
			shared.second = routes_[bed.sharedWith].first;
			if (shared.second != SpeakerLayout::npos)
				shared.gain = std::numbers::sqrt2 / 2.0;
		}

		const LowFrequencyNormalizer initial(static_cast<unsigned>(channels_), options.lowFrequencyStrength,
			options.sampleRate, options.maxFrames);
		latency_ = initial.latencyFrames();
		streams_.reserve(options.maxStreams);
		for (unsigned i = 0; i < options.maxStreams; ++i)
			streams_.emplace_back(initial);
		const size_t samples = channels_ * options.maxFrames;
		buses_[0].resize(samples);
		if (initial.enabled())
		{
			buses_[1].resize(samples);
			buses_[2].resize(samples);
			output_.resize(samples);
		}
	}

	std::array<double, 3> ObjectMixer::roomDirection(double x, double y, double z,
		double frontAnchor, double rearAnchor) noexcept
	{
		const double right = 2.0 * std::clamp(x, 0.0, 1.0) - 1.0;
		const double front = 1.0 - 2.0 * std::clamp(y, 0.0, 1.0);
		const double up = std::clamp(z, 0.0, 1.0);
		const double radius = (std::max)(std::abs(right), std::abs(front));
		if (radius == 0.0)
			// VBAP falls back to front for a zero vector; the field shows no bearing.
			return {0.0, 0.0, up == 0.0 ? 0.0 : 1.0};

		// Channel mixes put their speakers at the room corners. Map each floor
		// corner to the layout's own speaker, not a point between two speakers.
		constexpr double radians = std::numbers::pi / 180.0;
		const double angle = std::abs(std::atan2(right, front)) / radians;
		double warped;
		if (angle <= 45.0)
			warped = frontAnchor * angle / 45.0;
		else if (angle <= 90.0)
			warped = std::lerp(frontAnchor, 90.0, (angle - 45.0) / 45.0);
		else if (angle <= 135.0)
			warped = std::lerp(90.0, rearAnchor, (angle - 90.0) / 45.0);
		else
			warped = std::lerp(rearAnchor, 180.0, (angle - 135.0) / 45.0);
		const double azimuth = std::lerp(angle, warped, 1.0 - up) * radians;
		const double elevation = std::atan2(up, radius);
		const double horizontal = std::cos(elevation);
		return {(right < 0.0 ? -1.0 : 1.0) * std::sin(azimuth) * horizontal,
			std::cos(azimuth) * horizontal, std::sin(elevation)};
	}

	size_t ObjectMixer::channelCount() const noexcept
	{
		return channels_;
	}

	unsigned ObjectMixer::latencyFrames() const noexcept
	{
		return latency_;
	}

	void ObjectMixer::beginBlock(unsigned frames) noexcept
	{
		frames_ = frames <= options_.maxFrames ? frames : 0;
		for (Stream& stream : streams_)
			stream.added = false;
		used_ = {};
		auto& destination = output_.empty() ? buses_[0] : output_;
		std::fill_n(destination.data(), channels_ * frames_, 0.0);
	}

	bool ObjectMixer::addStream(unsigned stream, uint32_t objects, const uint8_t* properties, const float* planar,
		std::span<const ObjectPosition> positions, std::span<std::array<double, 3>> directions) noexcept
	{
		if (!frames_ || stream >= streams_.size() || !objects || objects > maxObjectsPerBlock
			|| !properties || !planar || streams_[stream].added)
			return false;

		Stream& state = streams_[stream];
		state.added = true;
		for (uint32_t k = 0; k < objects; ++k)
		{
			ObjectRecord record = decodeObjectRecord(properties + k * objectRecordBytes);
			const float* pcm = planar + size_t(k) * frames_;
			Slot& slot = state.objectSlots[k];
			const bool fresh = !slot.used || slot.identity != record.identity || slot.type != record.type
				|| hasFlag(record, ObjectFlag::Fresh);
			if (fresh)
			{
				slot = {};
				slot.identity = record.identity;
				slot.type = record.type;
			}
			slot.used = !hasFlag(record, ObjectFlag::Ends);
			const bool silent = std::all_of(pcm, pcm + frames_, [](float value) noexcept { return value == 0.0f; });
			double gain = options_.gain * (record.type == 1 ? options_.objectGain : options_.bedGain);
			if (options_.applyObjectGain && std::isfinite(record.gain))
				gain *= record.gain;
			if (record.type == 1)
			{
				if (k < positions.size())
				{
					// An object reports its position once and holds it. A block this
					// mixer did not render can have carried the report.
					const ObjectPosition& held = positions[k];
					if (held.flags && held.identity == record.identity && held.revision != slot.revision)
					{
						record.flags |= held.flags;
						record.x = held.x;
						record.y = held.y;
						record.z = held.z;
					}
					slot.revision = held.revision;
				}
				addDynamic(slot, record, pcm, gain, fresh, silent, state.normalizer);
				if (k < directions.size())
					directions[k] = slot.direction;
			}
			else if (!silent)
				addStatic(record.type, pcm, gain);
		}
		for (size_t k = objects; k < state.objectSlots.size(); ++k)
			state.objectSlots[k].used = false;

		if (state.normalizer.enabled())
		{
			flush(state);
			state.tail = LowFrequencyNormalizer::taps - 1;
		}
		return true;
	}

	void ObjectMixer::addDynamic(Slot& slot, const ObjectRecord& record, const float* pcm, double gain,
		bool fresh, bool silent, const LowFrequencyNormalizer& normalizer) noexcept
	{
		const bool update = hasFlag(record, ObjectFlag::PositionValid);
		if (update && std::isfinite(record.x) && std::isfinite(record.y) && std::isfinite(record.z))
		{
			if (hasFlag(record, ObjectFlag::RoomPosition))
				slot.direction = roomDirection(record.x, record.y, record.z, frontAnchor_, rearAnchor_);
			else
			{
				// NSP right/up/back to VBAP right/front/up.
				slot.direction = {record.x, -record.z, record.y};
			}
			slot.positioned = true;
		}
		Gains target{};
		if (!fresh && !update && !options_.applyObjectGain)
			target = slot.previous;
		else
		{
			std::span<double> main(target[0].data(), channels_);
			table_.pan(slot.direction, main);
			const auto fit = normalizer.fit(main);
			for (size_t c = 0; c < channels_; ++c)
			{
				main[c] *= gain;
				target[1][c] = main[c] * fit.a1;
				target[2][c] = main[c] * fit.a2;
			}
		}
		if (!silent)
		{
			if (!slot.positioned)
				++counters_.unpositioned;
			const Gains& start = options_.ramp && !fresh ? slot.previous : target;
			const size_t busCount = normalizer.enabled() ? 3 : 1;
			for (size_t bus = 0; bus < busCount; ++bus)
			{
				for (size_t c = 0; c < channels_; ++c)
					mix(bus, c, pcm, start[bus][c], target[bus][c]);
			}
		}
		// A silent block still sets the starting gains for the next ramp.
		slot.previous = target;
	}

	void ObjectMixer::addStatic(uint32_t type, const float* pcm, double gain) noexcept
	{
		bool routed = false;
		for (size_t bit = 1; bit < routes_.size(); ++bit)
		{
			const Route& route = routes_[bit];
			if (!(type & (1u << bit)) || route.first == SpeakerLayout::npos)
				continue;
			const double level = gain * route.gain;
			mix(0, route.first, pcm, level, level);
			if (route.second != SpeakerLayout::npos)
				mix(0, route.second, pcm, level, level);
			routed = true;
		}
		if (!routed)
			++counters_.unroutedStatic;
	}

	void ObjectMixer::mix(size_t bus, size_t channel, const float* pcm, double from, double to) noexcept
	{
		if (from == 0.0 && to == 0.0)
			return;
		auto& dst = buses_[bus];
		const size_t offset = channel * frames_;
		if (!used_[bus][channel])
		{
			std::fill_n(dst.begin() + offset, frames_, 0.0);
			used_[bus][channel] = true;
		}
		if (from == to)
		{
			for (unsigned i = 0; i < frames_; ++i)
				dst[offset + i] += pcm[i] * to;
		}
		else
		{
			const double increment = (to - from) * (1.0 / frames_);
			for (unsigned i = 0; i < frames_; ++i)
			{
				from += increment;
				dst[offset + i] += pcm[i] * from;
			}
		}
	}

	void ObjectMixer::flush(Stream& stream) noexcept
	{
		for (unsigned c = 0; c < channels_; ++c)
		{
			const size_t offset = size_t(c) * frames_;
			auto& main = buses_[0];
			if (!used_[0][c])
				std::fill_n(main.begin() + offset, frames_, 0.0);
			stream.normalizer.process(c, &main[offset], used_[1][c] ? &buses_[1][offset] : nullptr,
				used_[2][c] ? &buses_[2][offset] : nullptr, frames_);
			for (unsigned i = 0; i < frames_; ++i)
				output_[offset + i] += main[offset + i];
		}
		used_ = {};
	}

	void ObjectMixer::endBlock(double* const* output) noexcept
	{
		if (!frames_)
			return;
		// A missing stream supplies silence, not a pause in its FIR history.
		for (Stream& stream : streams_)
		{
			if (!stream.added && stream.tail)
			{
				flush(stream);
				stream.tail -= (std::min)(stream.tail, frames_);
			}
		}
		const auto& source = output_.empty() ? buses_[0] : output_;
		for (size_t c = 0; c < channels_; ++c)
			std::copy_n(source.begin() + c * frames_, frames_, output[c]);
		frames_ = 0;
	}

	void ObjectMixer::resetStream(unsigned stream) noexcept
	{
		if (stream >= streams_.size())
			return;
		Stream& state = streams_[stream];
		for (Slot& slot : state.objectSlots)
			slot.used = false;
		state.normalizer.reset();
		state.tail = 0;
	}

	void ObjectMixer::reset() noexcept
	{
		for (unsigned i = 0; i < streams_.size(); ++i)
			resetStream(i);
		frames_ = 0;
		counters_ = {};
	}

	ObjectMixer::Counters ObjectMixer::counters() const noexcept
	{
		return counters_;
	}
}
