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
	// The level is only as fine as what arrives: a recording endpoint that
	// hands over 480-frame packets at its own 16 ms cycle and stamps them
	// when they are read (VB-Audio Cable A, #575) moves the measured level
	// by hundreds of frames with where in an event each one lands, and the
	// average then wanders by several frames with no drift at all. The
	// average may therefore stray from the target by this share of the
	// largest arrival, and by driftHysteresisFrames at least, before a frame
	// is corrected. Chosen on the simulation of that cable and confirmed on
	// the two cables (1/16: 186 and 600 frames corrected a minute where
	// 2 frames alone corrected 5000 to 7300).
	constexpr double driftHysteresisPerArrival = 1.0 / 16.0;

	// One drain of the recording endpoint (#575). A driver that delivers in
	// bursts hands over several packets at once with one time between them
	// (VB-Audio Cable A stamps all three of its 256-frame packets with the
	// moment they arrived); the follower takes the drain for one arrival:
	// its total frames, timed by its first packet.
	struct CaptureArrival
	{
		unsigned frames = 0;
		uint64_t firstFrameNanos = 0;   // the first packet's time on Clock::nanoseconds' timeline; 0 for none

		void add(unsigned packetFrames, uint64_t packetFirstFrameNanos) noexcept
		{
			if (frames == 0)
				firstFrameNanos = packetFirstFrameNanos;
			frames += packetFrames;
		}
	};

	// What one ASIO period does with the queue.
	struct TakeAdjustment
	{
		unsigned hold = 0;     // frames of silence at the start of the period, not taken from the queue (0..frames)
		unsigned drop = 0;     // frames discarded from the head before taking (never uncovering the period, as now)
		bool repeat = false;   // take one frame less and repeat the last frame taken
	};

	// Keeps a recording endpoint of one device on the playback clock of another
	// (#575). The playback stream is the clock; the recording side delivers at
	// its own rate, a few hundred ppm away at most. The follower watches how
	// many recorded frames wait for the playback side and, once the stream has
	// settled, asks for one frame to be dropped or repeated whenever that level
	// leaves its target, so the input never runs dry and never overflows.
	//
	// A stream starts with a pre-roll: the application hears silence and
	// nothing is taken until the queue has reached the target, so the
	// follower starts where it means to stay instead of repairing a short
	// start frame by frame. A second of settling follows without
	// correction; its mean level seeds the average, and a start that is
	// still far off is aligned once, by a drop or by held silence.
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
		// and the time. Says what the period does with the queue.
		TakeAdjustment beforeTake(size_t pendingFrames, uint64_t nowNanos) noexcept;

		unsigned targetFrames() const noexcept {return target_;}     // the level it keeps, in frames
		bool settled() const noexcept {return settled_;}
		bool targetRaised() const noexcept {return targetRaised_;}   // true once the pre-roll or settling raised the target above the provisional one; cleared by takeTargetRaised()
		bool takeTargetRaised() noexcept;                            // returns targetRaised() and clears it
		uint64_t droppedFrames() const noexcept {return dropped_;}  // every frame it asked to drop, the alignment included
		uint64_t repeatedFrames() const noexcept {return repeated_;}
		uint64_t heldFrames() const noexcept {return held_;}         // silence the end-of-settling alignment held, not the pre-roll

	private:
		enum class Phase
		{
			PreRoll,
			Settling,
			Following,
		};

		void raiseTarget() noexcept;
		void startSettling() noexcept;
		unsigned holdFor(unsigned& remaining) const noexcept;

		unsigned rate_ = 0;
		unsigned periodFrames_ = 0;
		unsigned devicePeriodFrames_ = 0;
		unsigned bridge_ = 1;           // ASIO periods per device period: the calls one playback event makes
		unsigned provisionalTarget_ = 0;
		unsigned target_ = 0;
		unsigned maxPacket_ = 0;        // the largest packet seen before following
		unsigned settleCalls_ = 1;      // takes in the settling second
		unsigned calls_ = 0;            // takes seen while settling
		uint64_t preRollCalls_ = 0;
		unsigned landingHold_ = 0;      // pre-roll: silence still to hold in the event that lands on the target
		bool landing_ = false;
		unsigned alignmentHold_ = 0;    // silence the alignment has still to hold
		double alpha_ = 0.0;            // the average's weight per take
		double smoothed_ = 0.0;
		double settlingSum_ = 0.0;
		Phase phase_ = Phase::PreRoll;
		bool settled_ = false;
		bool targetRaised_ = false;
		bool havePacket_ = false;
		uint64_t lastPacketEndNanos_ = 0;
		uint64_t dropped_ = 0;
		uint64_t repeated_ = 0;
		uint64_t held_ = 0;
	};
}
