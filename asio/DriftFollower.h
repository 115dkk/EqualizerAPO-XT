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

#include "asio/ClockPair.h"
#include "asio/DriftResampler.h"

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
	// How far off its period every start expects a playback event to come,
	// before any has been seen. On the maintainer's PC a USB DAC's events came
	// up to 0.8 ms off and a virtual cable's up to 1.5 ms (#658).
	constexpr double driftExpectedLateSeconds = 0.002;
	// A playback event that comes this many device periods after the one
	// before it is a stall: the stream thread was not run, the playback
	// events of that time never came, and what the recorder delivered
	// meanwhile is in the queue on top of the level. The same share of a
	// period makes an event a slow one in the target's counters.
	constexpr unsigned driftStallNumerator = 7;
	constexpr unsigned driftStallDenominator = 4;
	constexpr double driftStallPeriods = static_cast<double>(driftStallNumerator) / driftStallDenominator;
	// How long the level is measured again after a stall before it is
	// aligned, once. On the reporter's pair of #658 (96 kHz, 512 frames,
	// 10 ms packets) one stall of 12 ms was trimmed a frame a period for
	// five and a half seconds, which a sweep timed against its own playback
	// reads as an input almost 2000 ppm off the output clock.
	constexpr double driftRecoverySeconds = 0.25;
	// The input reserve (#658): how much more input a stream that asks for
	// it keeps queued, and how far the level may then move either way
	// before anything is corrected. 18 ppm between two devices is 1.7 frames
	// a second at 96 kHz, which takes 46 minutes to cross 50 ms.
	constexpr double driftReserveSeconds = 0.05;
	// The fastest the level is taken to move by drift: what the anchor of a
	// stream with a reserve follows. Anything faster is a jump.
	constexpr double driftFastestPpm = 1000.0;

	// One drain of the recording endpoint (#575). A driver that delivers in
	// bursts hands over several packets at once with one time between them
	// (VB-Audio Cable A stamps all three of its 256-frame packets with the
	// moment they arrived); the follower takes the drain for one arrival:
	// its total frames, timed by its first packet. The largest packet is
	// kept as well, which tells a burst from a single packet.
	struct CaptureArrival
	{
		unsigned frames = 0;
		unsigned largestPacketFrames = 0;
		uint64_t firstFrameNanos = 0;   // the first packet's time on Clock::nanoseconds' timeline; 0 for none

		void add(unsigned packetFrames, uint64_t packetFirstFrameNanos) noexcept
		{
			if (frames == 0)
				firstFrameNanos = packetFirstFrameNanos;
			frames += packetFrames;
			if (packetFrames > largestPacketFrames)
				largestPacketFrames = packetFrames;
		}
	};

	// What one ASIO period does with the queue.
	struct TakeAdjustment
	{
		unsigned hold = 0;     // frames of silence at the start of the period, not taken from the queue (0..frames)
		unsigned drop = 0;     // frames discarded from the head before taking (never uncovering the period, as now)
		bool repeat = false;   // take one frame less and repeat the last frame taken
		bool discardQueue = false; // discard the pre-roll backlog before a clockless restart
		bool resample = false;
		DriftStep step;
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
	// correction, and its mean level is where the stream started. A level
	// that covers the playback period and leaves the queue room becomes the
	// target as it is: a start is never repaired frame by frame, because
	// one frame a period for some hundred frames is seconds of an input
	// that runs a thousandth off the output clock, and a measurement that
	// times a sweep against its own playback reads that as a wrong clock
	// (#658). Only a start that would run dry, or one more than a packet
	// too full, is aligned, once, by held silence or by a drop.
	//
	// The same holds later in the stream. One frame a period is for drift,
	// which moves the level by a few frames a second at most. A level that
	// jumps, because the stream thread was not run for some periods or
	// because the recorder lost a packet, is brought back to the target in
	// one drop or one stretch of silence, by its mean over a quarter of a
	// second, so the distance between what is played and what is recorded
	// is the same after the jump as before it. After a late playback event
	// that quarter second passes without correction.
	//
	// With device clock readings the reserve instead fixes the delay
	// before the first delivered frame and lets the input be resampled
	// continuously. The following describes the queue-only follower.
	// A stream may ask for a reserve instead (Start::reserveFrames). The
	// target is then that much higher, and no frame is dropped or repeated
	// for drift while the level stays within the reserve of it, so a sweep
	// that is timed against its own playback meets no correction at all
	// and reads the two clocks as they are. A level that reaches the end of
	// the reserve is brought back to the target in one alignment. A jump is
	// undone to where the level was before it, not to the target.
	class DriftFollower
	{
	public:
		// rate: the stream rate. periodFrames: the ASIO buffer. devicePeriodFrames:
		// the playback device period (bridge x periodFrames). packetFrames: the
		// recording period the stream opened with (the expected packet size).
		// What a start is given besides the stream itself.
		struct Start
		{
			// largestArrivalFrames() and latestEventFrames() of an earlier
			// settled run of the same stream, 0 for none. The pre-roll then
			// aims at the target that run learned, so a recorder that
			// delivers in bursts, or a machine that wakes the stream late,
			// has nothing left to teach the next start. The level that run
			// settled at is not taken over: where a start lands is a little
			// off its aim, the same way each time, and five starts on one
			// driver walked the level 60 to 400 frames away.
			unsigned arrivalFrames = 0;
			unsigned lateFrames = 0;
			// The most the target may be, 0 for no limit: what the queue can
			// hold with a playback period to spare. One stalled second must
			// not teach a target the queue can never reach, which would keep
			// the input silent in its pre-roll for good.
			unsigned targetLimitFrames = 0;
			// The input reserve, 0 for none: see the class comment.
			unsigned reserveFrames = 0;
			unsigned clockedTargetFrames = 0; // the target actually used, not the largest burst it covered
			double learnedPpm = 0.0;
			bool haveLearnedPpm = false;
		};

		void reset(unsigned rate, unsigned periodFrames, unsigned devicePeriodFrames, unsigned packetFrames, const Start& start) noexcept;
		void reset(unsigned rate, unsigned periodFrames, unsigned devicePeriodFrames, unsigned packetFrames) noexcept
		{
			reset(rate, periodFrames, devicePeriodFrames, packetFrames, Start());
		}

		// One drain entered the queue. frames: its total. firstFrameNanos: when
		// its first frame was recorded, on Clock::nanoseconds' timeline (the QPC
		// position IAudioCaptureClient::GetBuffer returns, x100); 0 when the
		// driver gave none, and then observedNanos (when the stream thread took
		// the drain) stands for its end. largestPacketFrames: the largest packet
		// of the drain; 0 when the drain is one packet. A drain of several
		// packets marks a recorder that hands over in bursts.
		void packet(unsigned frames, uint64_t firstFrameNanos, uint64_t observedNanos, unsigned largestPacketFrames = 0) noexcept;

		// Buffered streams only. outputFrame is the position of the first
		// frame we are about to submit, not the one already playing.
		void playbackClock(uint64_t frame, uint64_t nanos, uint64_t outputFrame, unsigned leadFrames = 0) noexcept;
		void recorderClock(uint64_t frame, uint64_t nanos, unsigned frames, bool discontinuity = false) noexcept;
		bool clockless() const noexcept {return clockless_;}
		uint64_t staleAlignments() const noexcept {return staleAlignments_;}
		const ClockPair& clocks() const noexcept {return clocks_;}
		unsigned landingDrop() const noexcept {return landingDrop_;}
		double peakDelayError() const noexcept {return peakError_;}
		double rmsDelayError() const noexcept;
		// True when the delay was placed and followed by the device clocks;
		// false without clock readings or after the fall-back to the queue.
		bool followedByClocks() const noexcept {return clocked_ && !clockless_ && settled_;}
		void saveRatio(Start& start) const noexcept;

		// Before one ASIO period is taken from the queue: the frames queued now
		// and the time. Says what the period does with the queue.
		TakeAdjustment beforeTake(size_t pendingFrames, uint64_t nowNanos) noexcept;

		unsigned targetFrames() const noexcept {return target_;}     // the level it keeps, in frames
		unsigned reserveFrames() const noexcept {return reserve_;}   // how far the level may move from it uncorrected; 0 without a reserve
		unsigned largestArrivalFrames() const noexcept {return maxPacket_;}   // the largest arrival it reckons with: stated at reset, seen until settled
		unsigned latestEventFrames() const noexcept {return seenLateFrames_;} // how far a playback event came off its period until settled, in frames
		bool settled() const noexcept {return settled_;}
		// True once the target is clearly above what the host could know: the
		// pre-roll or settling raised it above the provisional one, or the
		// start settled more than a quarter of an arrival above it. Cleared by
		// takeTargetRaised().
		bool targetRaised() const noexcept {return targetRaised_;}
		bool takeTargetRaised() noexcept;                            // returns targetRaised() and clears it
		uint64_t droppedFrames() const noexcept {return dropped_;}  // every frame it asked to drop, the alignment included
		uint64_t repeatedFrames() const noexcept {return repeated_;}
		uint64_t heldFrames() const noexcept {return held_;}         // silence the end-of-settling alignment held, not the pre-roll
		double settledLevel() const noexcept {return settledLevel_;} // the mean level of the settling second, before any alignment; 0 until settled
		// The alignments after a jump of the level, and what they dropped
		// and held; both are in droppedFrames() and heldFrames() as well.
		uint64_t realignments() const noexcept {return realignments_;}
		uint64_t realignedDroppedFrames() const noexcept {return realignedDropped_;}
		uint64_t realignedHeldFrames() const noexcept {return realignedHeld_;}

	private:
		enum class Phase
		{
			PreRoll,
			Settling,
			Following,
			Recovering,
		};

		TakeAdjustment clockedTake(size_t pendingFrames, uint64_t nowNanos) noexcept;
		double queueLevel(size_t pendingFrames, uint64_t nowNanos) const noexcept;
		bool observePlaybackEvent(uint64_t nowNanos) noexcept;
		TakeAdjustment preRoll(double level) noexcept;
		TakeAdjustment settle(double level) noexcept;
		TakeAdjustment follow(double level, bool stalled, double target, double band) noexcept;
		TakeAdjustment followReserve(double mean) noexcept;
		TakeAdjustment recover(double level, double target, double band) noexcept;
		TakeAdjustment align(double mean, double target, double band) noexcept;
		TakeAdjustment correctDrift(double band) noexcept;
		void unplaced() noexcept;
		ClockPair clocks_;
		bool clocked_ = false;
		bool clockless_ = false;        // the device clocks never placed the first period: the queue-only follower runs
		unsigned unplacedCalls_ = 0;
		double switchFrame_ = 0.0;
		double playbackOffset_ = 0.0;
		uint64_t lastPlayed_ = 0;
		uint64_t lastPlayNanos_ = 0;
		unsigned slot_ = 0;
		uint64_t recorderEnd_ = 0;
		uint64_t contiguous_ = 0; // frames after the last gap, including the filter history
		uint64_t staleAlignments_ = 0;
		bool gap_ = false;
		struct Drain
		{
			uint64_t firstFrame = 0, firstTime = 0;
			uint64_t lastEnd = 0, lastTime = 0;
			bool repeated = false;
		};
		Drain drain_;
		unsigned landingDrop_ = 0;
		double fraction_ = 0.0;
		double peakError_ = 0.0;
		double squaredError_ = 0.0;
		uint64_t errorCount_ = 0;

		void raiseTarget() noexcept;
		unsigned limited(unsigned target) const noexcept;
		unsigned margin() const noexcept;
		unsigned leastMargin() const noexcept;
		double hysteresis() const noexcept;
		void startSettling() noexcept;
		void startRecovering() noexcept;
		unsigned holdFor(unsigned& remaining) const noexcept;

		unsigned rate_ = 0;
		unsigned periodFrames_ = 0;
		unsigned devicePeriodFrames_ = 0;
		unsigned bridge_ = 1;           // ASIO periods per device period: the calls one playback event makes
		unsigned provisionalTarget_ = 0;
		unsigned targetLimit_ = 0;
		unsigned reserve_ = 0;
		double anchor_ = 0.0;           // with a reserve: where the level is, followed no faster than drift moves it
		double anchorStep_ = 0.0;       // the most the anchor moves in one watched quarter second
		unsigned target_ = 0;
		unsigned maxPacket_ = 0;        // the largest arrival stated, then seen, before following
		unsigned lateFrames_ = 0;       // how far off its period an event is expected to come: driftExpectedLateSeconds, or what was seen
		unsigned seenLateFrames_ = 0;   // the furthest one came off it before following, in this run or the one it learned from
		uint64_t lastEventNanos_ = 0;
		uint64_t lastTakeNanos_ = 0;
		unsigned sinceEventFrames_ = 0; // frames a recorder that hands over in bursts delivered since the last playback event
		bool bursts_ = false;           // a drain held several packets
		unsigned settleCalls_ = 1;      // takes in the settling second
		unsigned calls_ = 0;            // takes seen while settling
		unsigned recoveryCalls_ = 1;    // takes the level is measured for after a jump
		unsigned recovered_ = 0;        // takes seen since the jump
		double recoverySum_ = 0.0;
		unsigned watched_ = 0;          // takes of the quarter second being watched for a jump
		double watchSum_ = 0.0;
		uint64_t preRollCalls_ = 0;
		unsigned landingHold_ = 0;      // pre-roll: silence still to hold in the event that lands on the target
		bool landing_ = false;
		unsigned alignmentHold_ = 0;    // silence the alignment has still to hold
		double alpha_ = 0.0;            // the average's weight per take
		double smoothed_ = 0.0;
		double settlingSum_ = 0.0;
		double settledLevel_ = 0.0;
		Phase phase_ = Phase::PreRoll;
		bool settled_ = false;
		bool targetRaised_ = false;
		bool havePacket_ = false;
		uint64_t lastPacketEndNanos_ = 0;
		uint64_t dropped_ = 0;
		uint64_t repeated_ = 0;
		uint64_t held_ = 0;
		uint64_t realignments_ = 0;
		uint64_t realignedDropped_ = 0;
		uint64_t realignedHeld_ = 0;
	};
}
