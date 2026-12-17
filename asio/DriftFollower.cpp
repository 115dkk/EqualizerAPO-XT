/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/DriftFollower.h"

#include <algorithm>

namespace eapo::asio::wasapi
{
	void DriftFollower::reset(unsigned rate, unsigned periodFrames, unsigned devicePeriodFrames, unsigned packetFrames, const Start& start) noexcept
	{
		*this = DriftFollower();
		rate_ = rate;
		periodFrames_ = periodFrames;
		devicePeriodFrames_ = devicePeriodFrames;
		bridge_ = periodFrames != 0 ? std::max(1u, devicePeriodFrames / periodFrames) : 1u;
		targetLimit_ = start.targetLimitFrames;
		reserve_ = start.reserveFrames;
		anchorStep_ = static_cast<double>(rate) * driftRecoverySeconds * driftFastestPpm * 1e-6;
		maxPacket_ = std::max(packetFrames, start.arrivalFrames);
		seenLateFrames_ = start.lateFrames;
		lateFrames_ = std::max(static_cast<unsigned>(static_cast<double>(rate) * driftExpectedLateSeconds + 0.5), start.lateFrames);
		provisionalTarget_ = limited(devicePeriodFrames + maxPacket_ + margin() + reserve_);
		target_ = provisionalTarget_;
		// One second of takes.
		settleCalls_ = periodFrames != 0 ? std::max(1u, rate / periodFrames) : 1u;
		recoveryCalls_ = periodFrames != 0
			? std::max(1u, static_cast<unsigned>(static_cast<double>(rate) * driftRecoverySeconds / static_cast<double>(periodFrames))) : 1u;
		alpha_ = rate != 0 ? static_cast<double>(periodFrames) / (static_cast<double>(rate) * driftSmoothingSeconds) : 0.0;
	}

	void DriftFollower::packet(unsigned frames, uint64_t firstFrameNanos, uint64_t observedNanos, unsigned largestPacketFrames) noexcept
	{
		if (firstFrameNanos != 0 && rate_ != 0)
		{
			// A packet cannot end after it was taken. A time that would put
			// its end there, by more than half the packet (more than the
			// stamp's rounding), is the moment the packet arrived, not its
			// first frame: VB-Audio Cable A stamps all three packets of a
			// burst with the time it hands them over (#575). That time is
			// then the end.
			const uint64_t duration = static_cast<uint64_t>(static_cast<double>(frames) * 1e9 / static_cast<double>(rate_) + 0.5);
			const uint64_t end = firstFrameNanos + duration;
			const bool firstFrameTime = end <= observedNanos + duration / 2;
			lastPacketEndNanos_ = firstFrameTime ? end : std::min(firstFrameNanos, observedNanos);
		}
		else
		{
			lastPacketEndNanos_ = observedNanos;
		}
		// The recorder is read at its own events (#658), so one that hands
		// over a packet per event is seen packet by packet, and its packet
		// is the arrival the target covers. One drain with several packets
		// is a recorder that hands over in bursts (or a stream thread that
		// came late). The ones seen (VB-Audio Cable A and B, a streaming
		// microphone) do so irregularly, and with only their largest burst
		// to go by they ran dry: for them everything that arrives between
		// two playback events counts as one arrival, as it did when the
		// recorder was only read at those events.
		if (largestPacketFrames != 0 && frames > largestPacketFrames)
			bursts_ = true;
		if (bursts_)
			sinceEventFrames_ += frames;
		if (!settled_ && frames > maxPacket_)
			maxPacket_ = frames;
		havePacket_ = true;
	}

	// What the target keeps above a device period and an arrival: half an
	// arrival, or, where that is less, what a late playback event takes, the
	// band the average may stray by (a quarter of that) and a quarter of an
	// arrival. An event that wakes late finds more in the queue, and the
	// punctual one after it finds that much less: with 288-frame packets and
	// events up to 3 ms late, half a packet of margin ran dry. The late
	// event is the expected one until a later one has been seen.
	unsigned DriftFollower::margin() const noexcept
	{
		return std::max(maxPacket_ / 2, lateFrames_ + lateFrames_ / 4 + maxPacket_ / 4);
	}

	// The least a start may keep above a device period and an arrival and
	// still be left where it settled: a quarter of an arrival, or what the
	// latest event this stream has shown takes, with its band.
	unsigned DriftFollower::leastMargin() const noexcept
	{
		return std::max(maxPacket_ / 4, seenLateFrames_ + seenLateFrames_ / 4);
	}

	// How far the average may stray from the target before a frame is
	// corrected. Events that come off their period move the level by as much
	// with no drift at all, and a quarter of the furthest of them is what
	// the average of those moves stays within.
	double DriftFollower::hysteresis() const noexcept
	{
		return std::max({driftHysteresisFrames, driftHysteresisPerArrival * static_cast<double>(maxPacket_), static_cast<double>(seenLateFrames_) / 4.0});
	}

	// The target follows the largest arrival seen and the latest event: one
	// device period, one arrival and the margin.
	void DriftFollower::raiseTarget() noexcept
	{
		if (seenLateFrames_ > lateFrames_)
			lateFrames_ = seenLateFrames_;
		const unsigned target = limited(devicePeriodFrames_ + maxPacket_ + margin() + reserve_);
		if (target <= target_)
			return;
		target_ = target;
		if (target > provisionalTarget_)
			targetRaised_ = true;
	}

	unsigned DriftFollower::limited(unsigned target) const noexcept
	{
		return targetLimit_ != 0 && target > targetLimit_ ? targetLimit_ : target;
	}

	void DriftFollower::startSettling() noexcept
	{
		phase_ = Phase::Settling;
		calls_ = 0;
		settlingSum_ = 0.0;
	}

	void DriftFollower::startRecovering() noexcept
	{
		phase_ = Phase::Recovering;
		recovered_ = 0;
		recoverySum_ = 0.0;
		haveJumpMean_ = false;
	}

	unsigned DriftFollower::holdFor(unsigned& remaining) const noexcept
	{
		const unsigned hold = std::min(remaining, periodFrames_);
		remaining -= hold;
		return hold;
	}

	TakeAdjustment DriftFollower::beforeTake(size_t pendingFrames, uint64_t nowNanos) noexcept
	{
		// The queue's own count moves in whole packets; the frames recorded
		// since the last packet ended make the level a smooth measure.
		double undelivered = 0.0;
		if (havePacket_ && rate_ != 0 && nowNanos > lastPacketEndNanos_)
		{
			undelivered = static_cast<double>(nowNanos - lastPacketEndNanos_) * static_cast<double>(rate_) / 1e9;
			undelivered = std::min(undelivered, 2.0 * static_cast<double>(maxPacket_));
		}
		const double level = static_cast<double>(pendingFrames) + undelivered;
		TakeAdjustment adjustment;

		// How far the playback events come off their period, until settled.
		// One arrival bounds it: a single stall is not what every start
		// should wait for. Once settled, an event that comes that late is a
		// stall.
		bool stalled = false;
		if (nowNanos != lastEventNanos_ && rate_ != 0)
		{
			if (lastEventNanos_ != 0 && nowNanos > lastEventNanos_ && settled_)
			{
				const double spacing = static_cast<double>(nowNanos - lastEventNanos_) * static_cast<double>(rate_) / 1e9;
				stalled = spacing > driftStallPeriods * static_cast<double>(devicePeriodFrames_);
			}
			else if (lastEventNanos_ != 0 && nowNanos > lastEventNanos_)
			{
				const double spacing = static_cast<double>(nowNanos - lastEventNanos_) * static_cast<double>(rate_) / 1e9;
				// What a recorder that hands over in bursts delivered in
				// one playback interval. The time before the first event
				// and a stalled interval are not one: a stream that starts
				// finds a tenth of a second waiting, and taking that for an
				// arrival kept 8000 frames of input latency.
				if (sinceEventFrames_ > maxPacket_ && spacing <= driftStallPeriods * static_cast<double>(devicePeriodFrames_))
					maxPacket_ = sinceEventFrames_;
				const double off = spacing > static_cast<double>(devicePeriodFrames_) ? spacing - static_cast<double>(devicePeriodFrames_)
					: static_cast<double>(devicePeriodFrames_) - spacing;
				const unsigned late = static_cast<unsigned>(std::min(off, static_cast<double>(maxPacket_)) + 0.5);
				if (late > seenLateFrames_)
					seenLateFrames_ = late;
			}
			lastEventNanos_ = nowNanos;
		}
		if (nowNanos != lastTakeNanos_)
		{
			sinceEventFrames_ = 0;
			lastTakeNanos_ = nowNanos;
		}

		if (phase_ == Phase::PreRoll)
		{
			// Silence until a packet has come and the queue holds the target,
			// known from the largest packet so far. Counting calls from reset
			// finds the first ASIO period of each playback event: every reset
			// (createBuffers, a stream start, a rebridge after the serve loop)
			// comes before an event's first period, and every event makes
			// bridge_ calls.
			const unsigned slot = static_cast<unsigned>(preRollCalls_ % bridge_);
			preRollCalls_++;
			raiseTarget();
			if (landing_)
			{
				adjustment.hold = holdFor(landingHold_);
				if (slot == bridge_ - 1)
					startSettling();
				return adjustment;
			}
			// What the event's first period sees when the periods of an event
			// keep the target on average (the level falls by a period with
			// each one taken).
			const double aim = static_cast<double>(target_) + static_cast<double>(bridge_ - 1) * static_cast<double>(periodFrames_) / 2.0;
			if (!havePacket_ || slot != 0 || level + static_cast<double>(devicePeriodFrames_) <= aim)
			{
				adjustment.hold = periodFrames_;
				return adjustment;
			}
			if (level < aim)
			{
				// The landing: the next event would pass the aim, so this one
				// holds just enough silence that the next one starts on it,
				// and the follower starts at its target instead of trimming an
				// overshoot of up to a device period frame by frame.
				landingHold_ = static_cast<unsigned>(aim - level + 0.5);
				adjustment.hold = holdFor(landingHold_);
				if (bridge_ == 1)
					startSettling();
				else
					landing_ = true;
				return adjustment;
			}
			// Already past the aim (a queue that held more than the target
			// when the first packet came): settling starts with this period,
			// and the end of settling drops the excess.
			startSettling();
		}

		if (phase_ == Phase::Settling)
		{
			calls_++;
			settlingSum_ += level;
			if (calls_ == 1)
				smoothed_ = level;
			else
				smoothed_ += alpha_ * (level - smoothed_);
			if (calls_ < settleCalls_)
				return adjustment;

			// The end of settling: the mean level seeds the average. The
			// target is a device period and an arrival, which the queue must
			// hold, and the margin. A start that keeps the least margin is
			// safe, and one within an arrival above the target still has
			// room: the follower keeps such a start where it is. Anything
			// else is aligned once.
			settled_ = true;
			phase_ = Phase::Following;
			raiseTarget();
			const double mean = settlingSum_ / static_cast<double>(calls_);
			smoothed_ = mean;
			settledLevel_ = mean;
			const double target = static_cast<double>(target_);
			const double arrival = static_cast<double>(maxPacket_);
			if (mean - target > arrival)
			{
				adjustment.drop = static_cast<unsigned>(mean - target + 0.5);
				smoothed_ -= static_cast<double>(adjustment.drop);
				dropped_ += adjustment.drop;
			}
			else if (mean < static_cast<double>(devicePeriodFrames_ + maxPacket_ + leastMargin() + reserve_))
			{
				alignmentHold_ = static_cast<unsigned>(target - mean + 0.5);
				adjustment.hold = holdFor(alignmentHold_);
				smoothed_ += static_cast<double>(adjustment.hold);
				held_ += adjustment.hold;
			}
			else
			{
				// The host is told again only when the level it was told is
				// clearly short of this one.
				if (mean - target > arrival / 4.0)
					targetRaised_ = true;
				target_ = limited(static_cast<unsigned>(mean + 0.5));
			}
			anchor_ = smoothed_;
			return adjustment;
		}

		const double band = hysteresis();
		// What a jump is undone to: the target, or with a reserve the level
		// before the jump.
		const double target = reserve_ != 0 ? anchor_ : static_cast<double>(target_);
		if (phase_ == Phase::Following)
		{
			smoothed_ += alpha_ * (level - smoothed_);
			if (alignmentHold_ != 0)
			{
				adjustment.hold = holdFor(alignmentHold_);
				smoothed_ += static_cast<double>(adjustment.hold);
				held_ += adjustment.hold;
				return adjustment;
			}
			// A jump no late event announced (the recorder lost a packet):
			// drift is met a frame at a time as soon as the average leaves
			// the band, so the level never strays a quarter of an arrival
			// beyond it by drift. The average cannot show such a jump, because every
			// frame corrected is taken off it; the plain mean of each
			// quarter of a second can, and is then what the level is
			// aligned by.
			watched_++;
			watchSum_ += level;
			const double jump = band + std::max(static_cast<double>(maxPacket_) / 4.0, 16.0);
			if (stalled)
			{
				startRecovering();
			}
			else if (watched_ >= recoveryCalls_)
			{
				const double mean = watchSum_ / static_cast<double>(watched_);
				watched_ = 0;
				watchSum_ = 0.0;
				if (mean > target + jump || mean < target - jump)
				{
					phase_ = Phase::Recovering;
					jumpMean_ = mean;
					haveJumpMean_ = true;
				}
				else if (reserve_ != 0)
				{
					// The anchor follows the level as fast as drift can
					// move it. At the end of the reserve the level goes
					// back to the target, once.
					anchor_ += std::clamp(mean - anchor_, -anchorStep_, anchorStep_);
					const double off = anchor_ - static_cast<double>(target_);
					if (off > static_cast<double>(reserve_))
					{
						adjustment.drop = static_cast<unsigned>(off + 0.5);
						dropped_ += adjustment.drop;
						realignedDropped_ += adjustment.drop;
						realignments_++;
						anchor_ = static_cast<double>(target_);
						smoothed_ = anchor_;
						return adjustment;
					}
					if (off < -static_cast<double>(reserve_))
					{
						alignmentHold_ = static_cast<unsigned>(-off + 0.5);
						realignedHeld_ += alignmentHold_;
						realignments_++;
						anchor_ = static_cast<double>(target_);
						adjustment.hold = holdFor(alignmentHold_);
						smoothed_ += static_cast<double>(adjustment.hold);
						held_ += adjustment.hold;
						return adjustment;
					}
				}
			}
			// With a reserve drift is not met a frame at a time.
			if (reserve_ != 0 && phase_ == Phase::Following)
				return adjustment;
		}
		else if (stalled)
		{
			// Another stall while the level is measured: measured anew.
			startRecovering();
		}
		if (phase_ == Phase::Recovering)
		{
			double mean = jumpMean_;
			if (!haveJumpMean_)
			{
				recovered_++;
				recoverySum_ += level;
				if (recovered_ < recoveryCalls_)
					return adjustment;
				mean = recoverySum_ / static_cast<double>(recovered_);
			}
			haveJumpMean_ = false;
			watched_ = 0;
			watchSum_ = 0.0;
			phase_ = Phase::Following;
			smoothed_ = mean;
			if (mean - target > band)
			{
				adjustment.drop = static_cast<unsigned>(mean - target + 0.5);
				smoothed_ -= static_cast<double>(adjustment.drop);
				dropped_ += adjustment.drop;
				realignedDropped_ += adjustment.drop;
				realignments_++;
			}
			else if (target - mean > band)
			{
				alignmentHold_ = static_cast<unsigned>(target - mean + 0.5);
				realignedHeld_ += alignmentHold_;
				realignments_++;
				adjustment.hold = holdFor(alignmentHold_);
				smoothed_ += static_cast<double>(adjustment.hold);
				held_ += adjustment.hold;
			}
			return adjustment;
		}
		if (smoothed_ > static_cast<double>(target_) + band)
		{
			smoothed_ -= 1.0;
			dropped_++;
			adjustment.drop = 1;
		}
		else if (smoothed_ < static_cast<double>(target_) - band)
		{
			smoothed_ += 1.0;
			repeated_++;
			adjustment.repeat = true;
		}
		return adjustment;
	}

	bool DriftFollower::takeTargetRaised() noexcept
	{
		const bool raised = targetRaised_;
		targetRaised_ = false;
		return raised;
	}
}
