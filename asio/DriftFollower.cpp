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
		devicePeriodFrames_ = devicePeriodFrames;
		maxPacket_ = packetFrames;
		provisionalTarget_ = devicePeriodFrames + packetFrames + packetFrames / 2;
		target_ = provisionalTarget_;
		// The first second of takes.
		settleCalls_ = periodFrames != 0 ? std::max(1u, rate / periodFrames) : 1u;
		alpha_ = rate != 0 ? static_cast<double>(periodFrames) / (static_cast<double>(rate) * driftSmoothingSeconds) : 0.0;
	}

	void DriftFollower::packet(unsigned frames, uint64_t firstFrameNanos, uint64_t observedNanos) noexcept
	{
		if (!settled_ && frames > maxPacket_)
			maxPacket_ = frames;
		if (firstFrameNanos != 0 && rate_ != 0)
			lastPacketEndNanos_ = firstFrameNanos + static_cast<uint64_t>(static_cast<double>(frames) * 1e9 / static_cast<double>(rate_) + 0.5);
		else
			lastPacketEndNanos_ = observedNanos;
		havePacket_ = true;
	}

	long DriftFollower::beforeTake(size_t pendingFrames, uint64_t nowNanos) noexcept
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
		if (!haveLevel_)
		{
			smoothed_ = level;
			haveLevel_ = true;
		}
		else
		{
			smoothed_ += alpha_ * (level - smoothed_);
		}

		if (!settled_)
		{
			calls_++;
			if (calls_ < settleCalls_)
				return 0;
			settled_ = true;
			const unsigned target = devicePeriodFrames_ + maxPacket_ + maxPacket_ / 2;
			if (target > provisionalTarget_)
				targetRaised_ = true;
			target_ = target;
			// The alignment: a start with far more queued than the target
			// loses the excess at once, in the lead-in, before anyone
			// measures.
			const double excess = smoothed_ - static_cast<double>(target_);
			if (excess > static_cast<double>(maxPacket_))
			{
				const long drop = static_cast<long>(excess + 0.5);
				smoothed_ -= static_cast<double>(drop);
				dropped_ += static_cast<uint64_t>(drop);
				return drop;
			}
			return 0;
		}

		if (smoothed_ > static_cast<double>(target_) + driftHysteresisFrames)
		{
			smoothed_ -= 1.0;
			dropped_++;
			return 1;
		}
		if (smoothed_ < static_cast<double>(target_) - driftHysteresisFrames)
		{
			smoothed_ += 1.0;
			repeated_++;
			return -1;
		}
		return 0;
	}

	bool DriftFollower::takeTargetRaised() noexcept
	{
		const bool raised = targetRaised_;
		targetRaised_ = false;
		return raised;
	}
}
