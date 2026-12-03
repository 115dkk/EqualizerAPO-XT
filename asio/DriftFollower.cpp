/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/DriftFollower.h"

#include <algorithm>

namespace eapo::asio::wasapi
{
	void DriftFollower::reset(unsigned rate, unsigned periodFrames, unsigned devicePeriodFrames, unsigned packetFrames) noexcept
	{
		*this = DriftFollower();
		rate_ = rate;
		periodFrames_ = periodFrames;
		devicePeriodFrames_ = devicePeriodFrames;
		bridge_ = periodFrames != 0 ? std::max(1u, devicePeriodFrames / periodFrames) : 1u;
		maxPacket_ = packetFrames;
		provisionalTarget_ = devicePeriodFrames + packetFrames + packetFrames / 2;
		target_ = provisionalTarget_;
		// One second of takes.
		settleCalls_ = periodFrames != 0 ? std::max(1u, rate / periodFrames) : 1u;
		alpha_ = rate != 0 ? static_cast<double>(periodFrames) / (static_cast<double>(rate) * driftSmoothingSeconds) : 0.0;
	}

	void DriftFollower::packet(unsigned frames, uint64_t firstFrameNanos, uint64_t observedNanos) noexcept
	{
		if (!settled_ && frames > maxPacket_)
			maxPacket_ = frames;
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
			lastPacketEndNanos_ = end <= observedNanos + duration / 2 ? end : std::min(firstFrameNanos, observedNanos);
		}
		else
		{
			lastPacketEndNanos_ = observedNanos;
		}
		havePacket_ = true;
	}

	// The target follows the largest packet seen: one device period, one
	// packet and half a packet.
	void DriftFollower::raiseTarget() noexcept
	{
		const unsigned target = devicePeriodFrames_ + maxPacket_ + maxPacket_ / 2;
		if (target <= target_)
			return;
		target_ = target;
		if (target > provisionalTarget_)
			targetRaised_ = true;
	}

	void DriftFollower::startSettling() noexcept
	{
		phase_ = Phase::Settling;
		calls_ = 0;
		settlingSum_ = 0.0;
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

			// The end of settling: the mean level seeds the average, and a
			// start still far from the target is aligned once.
			settled_ = true;
			phase_ = Phase::Following;
			raiseTarget();
			const double mean = settlingSum_ / static_cast<double>(calls_);
			smoothed_ = mean;
			const double target = static_cast<double>(target_);
			if (mean - target > static_cast<double>(maxPacket_))
			{
				adjustment.drop = static_cast<unsigned>(mean - target + 0.5);
				smoothed_ -= static_cast<double>(adjustment.drop);
				dropped_ += adjustment.drop;
			}
			else if (target - mean > static_cast<double>(maxPacket_) / 2.0)
			{
				alignmentHold_ = static_cast<unsigned>(target - mean + 0.5);
				adjustment.hold = holdFor(alignmentHold_);
				smoothed_ += static_cast<double>(adjustment.hold);
				held_ += adjustment.hold;
			}
			return adjustment;
		}

		smoothed_ += alpha_ * (level - smoothed_);
		if (alignmentHold_ != 0)
		{
			adjustment.hold = holdFor(alignmentHold_);
			smoothed_ += static_cast<double>(adjustment.hold);
			held_ += adjustment.hold;
			return adjustment;
		}
		const double hysteresis = std::max(driftHysteresisFrames, driftHysteresisPerArrival * static_cast<double>(maxPacket_));
		if (smoothed_ > static_cast<double>(target_) + hysteresis)
		{
			smoothed_ -= 1.0;
			dropped_++;
			adjustment.drop = 1;
		}
		else if (smoothed_ < static_cast<double>(target_) - hysteresis)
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
