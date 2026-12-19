/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/DriftFollower.h"

#include <algorithm>
#include <cmath>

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
		if (reserve_ != 0)
			clocks_.reset(rate, start.haveLearnedPpm, start.learnedPpm);
		anchorStep_ = static_cast<double>(rate) * driftRecoverySeconds * driftFastestPpm * 1e-6;
		maxPacket_ = std::max(packetFrames, start.arrivalFrames);
		seenLateFrames_ = start.lateFrames;
		lateFrames_ = std::max(static_cast<unsigned>(static_cast<double>(rate) * driftExpectedLateSeconds + 0.5), start.lateFrames);
		provisionalTarget_ = limited(devicePeriodFrames + maxPacket_ + margin() + reserve_);
		if (reserve_ != 0 && start.clockedTargetFrames != 0)
			provisionalTarget_ = limited(start.clockedTargetFrames);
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
		if (reserve_ != 0 && drain_.firstTime != 0)
		{
			// Decide once for the whole drain, after GetBuffer has supplied
			// all its packets. The first usable stamp may follow a flagged
			// packet. A repeated stamp times the end of its burst, even when
			// several bursts waited through a stall and arrived together.
			const double duration = static_cast<double>(drain_.lastEnd - drain_.firstFrame) * 1e9 / rate_;
			if (drain_.repeated || static_cast<double>(drain_.firstTime) + duration / 2 > static_cast<double>(observedNanos))
				clocks_.recorder(drain_.lastEnd, std::min(drain_.lastTime, observedNanos));
			else
				clocks_.recorder(drain_.firstFrame, drain_.firstTime);
			drain_ = {};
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

	void DriftFollower::playbackClock(uint64_t frame, uint64_t nanos, uint64_t outputFrame, unsigned leadFrames) noexcept
	{
		if (clockless_)
			return;
		clocked_ = true;
		if (nanos > lastPlayNanos_)
		{
			if (frame < lastPlayed_)
				playbackOffset_ += static_cast<double>(frame) - clocks_.playbackFrameAt(nanos);
			lastPlayed_ = frame;
			lastPlayNanos_ = nanos;
			clocks_.playback(frame, nanos);
		}
		// The endpoint already has the silent prime. The block submitted
		// at this switch plays that many frames later. Each bridged ASIO
		// slot advances the switch position by its own period below.
		switchFrame_ = static_cast<double>(outputFrame) - leadFrames + playbackOffset_;
		slot_ = 0;
	}

	void DriftFollower::recorderClock(uint64_t frame, uint64_t nanos, unsigned frames, bool discontinuity) noexcept
	{
		if (clockless_)
			return;
		if (discontinuity || (nanos != 0 && contiguous_ != 0 && frame != recorderEnd_))
		{
			contiguous_ = 0;
			gap_ = settled_;
			drain_ = {};
		}
		contiguous_ += frames;
		// A flagged timestamp is not an observation. Still account for the
		// samples that entered the queue since the last timed packet.
		recorderEnd_ = (nanos != 0 ? frame : recorderEnd_) + frames;
		if (nanos == 0)
			return;
		if (drain_.firstTime == 0)
		{
			drain_.firstFrame = frame;
			drain_.firstTime = nanos;
		}
		drain_.repeated = drain_.lastTime == nanos;
		drain_.lastEnd = recorderEnd_;
		drain_.lastTime = nanos;
	}

	void DriftFollower::saveRatio(Start& start) const noexcept
	{
		if (!followedByClocks())
			return;
		start.clockedTargetFrames = target_;
		if (clocks_.valid() || clocks_.seeded())
		{
			start.learnedPpm = (clocks_.ratio() - 1.0) * 1e6;
			start.haveLearnedPpm = true;
		}
	}

	double DriftFollower::rmsDelayError() const noexcept
	{
		return errorCount_ != 0 ? std::sqrt(squaredError_ / static_cast<double>(errorCount_)) : 0.0;
	}

	TakeAdjustment DriftFollower::clockedTake(size_t pendingFrames, uint64_t nowNanos) noexcept
	{
		TakeAdjustment adjustment;
		const double position = switchFrame_;
		switchFrame_ += periodFrames_;
		const bool firstSlot = slot_++ == 0;
		if (!settled_)
		{
			// A burst too large for even the reserve needs a larger queue
			// target before landing. Never learn a delay from wake jitter.
			if (maxPacket_ + devicePeriodFrames_ > target_)
				raiseTarget();
			if (!clocks_.canPlace())
			{
				unplaced();
				adjustment.hold = periodFrames_;
				return adjustment;
			}
		}

		// The queue includes the filter history. Its cursor is 32 input
		// frames ahead of the sample heard by the application. Express the
		// specified delay (including those 32 frames) on the playback clock.
		const double desired = clocks_.recorderFrameFor(position - target_ - DriftResampler::delayFrames) + DriftResampler::delayFrames;
		const double head = static_cast<double>(recorderEnd_) - static_cast<double>(pendingFrames) + DriftResampler::historyFrames;
		double error = desired - head - fraction_;
		const double ratio = clocks_.ratio();
		adjustment.step.phase = fraction_;
		if (settled_)
		{
			// A jump that persists for a quarter second is a stall or a
			// missing packet. The clock fit gives its size directly, without
			// averaging the wake times of the events after it.
			const double jump = hysteresis() + std::max(maxPacket_ / 4.0, 16.0);
			// With no recorder observation for a second, the extrapolated
			// frame can look perfect even as the queue runs dry. Bound the
			// actual queue independently, once per playback event.
			const uint64_t lastTimed = clocks_.recorderNanos();
			const bool stale = nowNanos > lastTimed && nowNanos - lastTimed > 1000000000ull;
			if (stale)
			{
				const double distance = static_cast<double>(pendingFrames) - target_;
				error = firstSlot && std::abs(distance) > reserve_ ? distance : 0.0;
			}
			watched_ = !stale && (gap_ || std::abs(error) > jump) ? watched_ + 1 : 0;
			if (alignmentHold_ == 0 && (watched_ >= recoveryCalls_ || std::abs(error) > reserve_))
			{
				watched_ = 0;
				gap_ = false;
				if (stale)
					staleAlignments_++;
				if (error < 0.0)
				{
					alignmentHold_ = static_cast<unsigned>(std::min(-error / ratio + 0.5, static_cast<double>(target_ + reserve_)));
					realignedHeld_ += alignmentHold_;
					realignments_++;
				}
				else if (error + fraction_ < static_cast<double>(pendingFrames))
				{
					adjustment.drop = static_cast<unsigned>(error + fraction_);
					adjustment.step.phase = error + fraction_ - adjustment.drop;
					error = 0.0;
				}
			}
			if (alignmentHold_ != 0)
			{
				adjustment.hold = holdFor(alignmentHold_);
				held_ += adjustment.hold;
				error += adjustment.hold * ratio;
			}
		}
		else
		{
			// Keep whole silent periods until the first complete period can
			// be placed, with all its history already recorded. Set the
			// fractional cursor once, before delivering any input.
			// Never take a sample or filter tap from before a capture gap.
			const size_t obsolete = pendingFrames > contiguous_ ? pendingFrames - static_cast<size_t>(contiguous_) : 0;
			if (error < static_cast<double>(obsolete) || error >= static_cast<double>(pendingFrames))
			{
				unplaced();
				adjustment.hold = periodFrames_;
				return adjustment;
			}
			adjustment.drop = static_cast<unsigned>(error);
			adjustment.step.phase = error - adjustment.drop;
			error = 0.0;
		}
		adjustment.resample = true;
		// Positive error: the input is too old. Consume a little faster,
		// with a 20 s time constant, at most 20 ppm either way.
		adjustment.step.ratio = ratio * (1.0 + std::clamp(error / (20.0 * rate_), -20e-6, 20e-6));
		const unsigned give = periodFrames_ - adjustment.hold;
		const unsigned needed = DriftResampler::required(give, adjustment.step);
		if (static_cast<size_t>(adjustment.drop) + needed > pendingFrames)
		{
			if (!settled_)
			{
				unplaced();
				adjustment = {};
				adjustment.hold = periodFrames_;
				return adjustment;
			}
			if (pendingFrames < needed)
				return adjustment; // queue underrun: keep the cursor for the next take
			// As in the queue-only follower, a drop cannot uncover the period.
			const unsigned spare = static_cast<unsigned>(pendingFrames - needed);
			error += adjustment.drop - spare;
			adjustment.drop = spare;
		}
		dropped_ += adjustment.drop;
		if (settled_ && adjustment.drop != 0)
		{
			realignedDropped_ += adjustment.drop;
			realignments_++;
		}
		if (!settled_)
		{
			landingDrop_ = adjustment.drop;
			settledLevel_ = target_;
			settled_ = true;
		}
		fraction_ = adjustment.step.nextPhase(give);
		const double delayError = error / ratio;
		peakError_ = std::max(peakError_, std::abs(delayError));
		squaredError_ += delayError * delayError;
		errorCount_++;
		return adjustment;
	}

	void DriftFollower::unplaced() noexcept
	{
		// A recorder that gives no usable packet times, or clocks that never
		// let the first period be placed, must not keep the input silent:
		// after two seconds the queue-only follower takes over from its own
		// pre-roll, as with Input buffering before device clocks were read.
		// Nothing has been delivered yet, so it starts as on any start.
		if (++unplacedCalls_ >= 2 * settleCalls_ && slot_ == 1)
			clockless_ = true;
	}

	TakeAdjustment DriftFollower::beforeTake(size_t pendingFrames, uint64_t nowNanos) noexcept
	{
		if (reserve_ != 0 && clocked_ && !clockless_)
		{
			TakeAdjustment clocked = clockedTake(pendingFrames, nowNanos);
			if (clockless_)
			{
				// This silent slot zero is also the first slot of the new
				// pre-roll. No samples from the clock timeout may escape.
				clocked.discardQueue = true;
				landingDrop_ = static_cast<unsigned>(pendingFrames);
				dropped_ += landingDrop_;
				preRollCalls_ = 1;
				landing_ = false;
				landingHold_ = 0;
				havePacket_ = false;
				sinceEventFrames_ = 0;
				lastTakeNanos_ = lastEventNanos_ = nowNanos;
			}
			return clocked;
		}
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
