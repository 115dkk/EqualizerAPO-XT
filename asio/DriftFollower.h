/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The drift follower of the WASAPI exclusive target (#575): what keeps the
	recording endpoint of one device on the playback clock of another, so a
	measurement microphone and a DAC can be one ASIO device. Pure arithmetic
	on frame counts and times: no Windows call, no allocation, nothing from
	the Common library. It compiles into the wrapper DLL, the probe and the
	tests alike.
*/

#pragma once

#include <cstddef>
#include <cstdint>

namespace eapo::asio::wasapi
{
	// Tuning, not yet measured on hardware: the time constant of the level's
	// average, and how far that average may stray from the target before a
	// frame is dropped or repeated. A later measurement changes them here
	// only.
	constexpr double driftSmoothingSeconds = 0.5;
	constexpr double driftHysteresisFrames = 2.0;

	// Keeps a recording endpoint of one device on the playback clock of another
	// (#575). The playback stream is the clock; the recording side delivers at
	// its own rate, a few hundred ppm away at most. The follower watches how
	// many recorded frames wait for the playback side and, once the stream has
	// settled, asks for one frame to be dropped or repeated whenever that level
	// leaves its target, so the input never runs dry and never overflows.
	class DriftFollower
	{
	public:
		// rate: the stream rate. periodFrames: the ASIO buffer. devicePeriodFrames:
		// the playback device period (bridge x periodFrames). packetFrames: the
		// recording period the stream opened with (the expected packet size).
		void reset(unsigned rate, unsigned periodFrames, unsigned devicePeriodFrames, unsigned packetFrames) noexcept;

		// A captured packet entered the queue. firstFrameNanos: when its first
		// frame was recorded, on Clock::nanoseconds' timeline (the QPC position
		// IAudioCaptureClient::GetBuffer returns, x100); 0 when the driver gave
		// none, and then observedNanos (when the stream thread took the packet)
		// stands for the packet's end.
		void packet(unsigned frames, uint64_t firstFrameNanos, uint64_t observedNanos) noexcept;

		// Before one ASIO period is taken from the queue: the frames queued now
		// and the time. Returns how many frames to drop before taking (> 0), or
		// -1 to take one frame less and repeat the last frame, or 0.
		long beforeTake(size_t pendingFrames, uint64_t nowNanos) noexcept;

		unsigned targetFrames() const noexcept {return target_;}     // the level it keeps, in frames
		bool settled() const noexcept {return settled_;}
		bool targetRaised() const noexcept {return targetRaised_;}   // true once, after settling raised the target above the provisional one; cleared by takeTargetRaised()
		bool takeTargetRaised() noexcept;                            // returns targetRaised() and clears it
		uint64_t droppedFrames() const noexcept {return dropped_;}  // every frame it asked to drop, the alignment included
		uint64_t repeatedFrames() const noexcept {return repeated_;}

	private:
		unsigned rate_ = 0;
		unsigned devicePeriodFrames_ = 0;
		unsigned provisionalTarget_ = 0;
		unsigned target_ = 0;
		unsigned maxPacket_ = 0;        // the largest packet seen while settling
		unsigned settleCalls_ = 1;      // takes in the first second
		unsigned calls_ = 0;            // takes seen while settling
		double alpha_ = 0.0;            // the average's weight per take
		double smoothed_ = 0.0;
		bool haveLevel_ = false;
		bool settled_ = false;
		bool targetRaised_ = false;
		bool havePacket_ = false;
		uint64_t lastPacketEndNanos_ = 0;
		uint64_t dropped_ = 0;
		uint64_t repeated_ = 0;
	};
}
