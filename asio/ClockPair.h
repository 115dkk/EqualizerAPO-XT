/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>

namespace eapo::asio::wasapi
{
	// Two fits against the same QPC timeline. Neither observation is timed
	// by the thread that happened to read it.
	class ClockPair
	{
	public:
		void reset(unsigned rate, bool seeded = false, double learnedPpm = 0.0) noexcept;
		void playback(uint64_t frame, uint64_t nanos) noexcept;
		void recorder(uint64_t frame, uint64_t nanos) noexcept;
		bool canPlace() const noexcept {return playback_.advanced && recorder_.lastNanos != 0;}
		bool valid() const noexcept {return span() >= 1.0;}
		uint64_t recorderNanos() const noexcept {return recorder_.lastNanos;}
		bool seeded() const noexcept {return seeded_;}
		double ratio() const noexcept;
		double ppm() const noexcept;
		double recorderFrameAt(uint64_t nanos) const noexcept {return recorder_.at(nanos);}
		double playbackFrameAt(uint64_t nanos) const noexcept {return playback_.at(nanos);}
		double recorderFrameFor(double playbackFrame) const noexcept;

	private:
		struct Point
		{
			double nanos = 0.0;
			double frame = 0.0;
			unsigned samples = 0;
		};

		struct Line
		{
			void add(uint64_t frame, uint64_t nanos, double rate) noexcept;
			double at(uint64_t nanos) const noexcept;
			double span() const noexcept;

			// Average before decimation so that timestamp noise from a single
			// packet does not stand for a whole quarter second.
			static constexpr unsigned capacity = 120;
			Point points[capacity] = {};
			unsigned next = 0;
			unsigned count = 0;
			uint64_t firstNanos = 0;
			uint64_t lastNanos = 0;
			uint64_t lastFrame = 0;
			bool advanced = false;
			Point center;
			double slope = 1.0; // frames per second
		};

		double span() const noexcept;
		Line playback_;
		Line recorder_;
		double rate_ = 0.0;
		bool seeded_ = false;
		double seed_ = 1.0;
	};
}
