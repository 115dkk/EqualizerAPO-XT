/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/ClockPair.h"

#include <algorithm>
#include <cmath>

namespace eapo::asio::wasapi
{
	void ClockPair::reset(unsigned rate, bool seeded, double learnedPpm) noexcept
	{
		*this = ClockPair();
		rate_ = rate;
		seeded_ = seeded && std::abs(learnedPpm) <= 1000.0;
		seed_ = seeded_ ? 1.0 + learnedPpm * 1e-6 : 1.0;
		playback_.slope = rate_;
		recorder_.slope = rate_ * seed_;
	}

	void ClockPair::Line::add(uint64_t frame, uint64_t nanos, double rate) noexcept
	{
		if (nanos <= lastNanos || (lastNanos != 0 && frame == lastFrame))
			return;
		if (frame < lastFrame)
		{
			// A new position origin on the same QPC timeline. Keep the
			// previous rate until the new epoch has a second of its own.
			firstNanos = lastNanos = 0;
			count = next = 0;
			advanced = false;
		}
		if (lastNanos != 0)
		{
			// A stopped clock resumes at its old position. A fit across that
			// break would report the stall as a rate change for 30 seconds.
			const double elapsed = static_cast<double>(nanos - lastNanos) * 1e-9;
			if (std::abs(static_cast<double>(frame - lastFrame) - elapsed * slope) > rate * (0.002 + elapsed * 0.002))
			{
				firstNanos = 0;
				count = 0;
				next = 0;
			}
			advanced = true;
		}
		constexpr uint64_t quarter = 250000000;
		if (count == 0 || (nanos - firstNanos) / quarter != (lastNanos - firstNanos) / quarter)
		{
			if (count == 0)
				firstNanos = nanos;
			points[next] = {};
			next = (next + 1) % capacity;
			count = std::min(capacity, count + 1);
		}
		lastNanos = nanos;
		lastFrame = frame;
		Point& bucket = points[(next + capacity - 1) % capacity];
		bucket.samples++;
		bucket.nanos += (static_cast<double>(nanos) - bucket.nanos) / bucket.samples;
		bucket.frame += (static_cast<double>(frame) - bucket.frame) / bucket.samples;

		// Center first: QPC may have been running for months. The fitted
		// line passes through the centroid, even before we trust its slope.
		center = {};
		for (unsigned i = 0; i < count; i++)
		{
			// Weight a partial bucket by the observations it actually holds.
			center.samples += points[i].samples;
			center.nanos += points[i].nanos * points[i].samples;
			center.frame += points[i].frame * points[i].samples;
		}
		center.nanos /= center.samples;
		center.frame /= center.samples;
		if (span() < 1.0 || count < 2)
			return;
		double xx = 0.0, xy = 0.0;
		for (unsigned i = 0; i < count; i++)
		{
			const double x = (points[i].nanos - center.nanos) * 1e-9;
			xx += points[i].samples * x * x;
			xy += points[i].samples * x * (points[i].frame - center.frame);
		}
		const double fit = xy / xx;
		if (std::abs(fit - rate) <= rate * 0.002)
			slope = fit;
	}

	double ClockPair::Line::at(uint64_t nanos) const noexcept
	{
		return center.frame + (static_cast<double>(nanos) - center.nanos) * 1e-9 * slope;
	}

	double ClockPair::Line::span() const noexcept
	{
		return static_cast<double>(lastNanos - firstNanos) * 1e-9;
	}

	void ClockPair::playback(uint64_t frame, uint64_t nanos) noexcept
	{
		playback_.add(frame, nanos, rate_);
	}

	void ClockPair::recorder(uint64_t frame, uint64_t nanos) noexcept
	{
		recorder_.add(frame, nanos, rate_);
	}

	double ClockPair::span() const noexcept
	{
		return std::min(playback_.span(), recorder_.span());
	}

	double ClockPair::ppm() const noexcept
	{
		return (recorder_.slope / playback_.slope - 1.0) * 1e6;
	}

	double ClockPair::ratio() const noexcept
	{
		const double measured = 1.0 + std::clamp(ppm(), -1000.0, 1000.0) * 1e-6;
		const double weight = seeded_ ? std::clamp((span() - 10.0) / 10.0, 0.0, 1.0) : 1.0;
		return seed_ + weight * (measured - seed_);
	}

	double ClockPair::recorderFrameFor(double playbackFrame) const noexcept
	{
		const uint64_t now = playback_.lastNanos;
		return recorderFrameAt(now) + (playbackFrame - playbackFrameAt(now)) * recorder_.slope / playback_.slope;
	}
}
