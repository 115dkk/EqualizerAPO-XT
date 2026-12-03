/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <optional>

#include "runtime/ipc/TailBeacon.h"

namespace eapo::host
{
	struct TailHold
	{
		// Output quiet this long after the last application stopped. Longer
		// than any gap a reverb's pre-delay or a spaced echo leaves inside the
		// response, so a tail that falls silent for a moment and comes back is
		// not cut at the gap; a silence of more than 2 s inside the response
		// still is (docs/features/tails.md).
		static constexpr std::uint32_t quietMs = 2000;
		static constexpr std::uint32_t unpublishedMs = 1000; // no tail section: no APO is there to keep running
		static constexpr std::uint32_t capMs = 60000;        // never longer than this after the last application stopped
	};

	enum class TailAction { Stay, Open, Close };
	enum class TailCloseReason { None, Quiet, Unpublished, Cap };

	class TailKeepalivePolicy
	{
	public:
		// streamOpen: whether the keepalive stream is open now. otherActive:
		// whether any audio session of another process is active on the
		// endpoint. nowMs and the snapshot times are 32-bit millisecond
		// counters (TailBeacon.h) compared by unsigned subtraction.
		TailAction step(bool streamOpen, bool otherActive, std::uint32_t nowMs,
			const std::optional<eapo::ipc::tail::Snapshot>& tail) noexcept
		{
			if (!streamOpen)
			{
				drainStart_.reset();
				return otherActive ? TailAction::Open : TailAction::Stay;
			}
			if (otherActive)
			{
				drainStart_.reset();
				return TailAction::Stay;
			}
			if (!drainStart_)
				drainStart_ = nowMs;
			const std::uint32_t drainMs = nowMs - *drainStart_;
			if (drainMs >= TailHold::capMs)
				return close(TailCloseReason::Cap, drainMs);
			if (!tail)
			{
				if (drainMs >= TailHold::unpublishedMs)
					return close(TailCloseReason::Unpublished, drainMs);
				return TailAction::Stay;
			}

			std::uint32_t quietSince = *drainStart_;
			if (static_cast<std::int32_t>(tail->lastAudibleMs - *drainStart_) > 0)
				quietSince = tail->lastAudibleMs;
			if (nowMs - quietSince >= TailHold::quietMs)
				return close(TailCloseReason::Quiet, drainMs);
			return TailAction::Stay;
		}

		TailCloseReason lastCloseReason() const noexcept
		{
			return closeReason_;
		}

		// Milliseconds from the last application's stop to the Close.
		std::uint32_t lastDrainMs() const noexcept
		{
			return closeDrainMs_;
		}

	private:
		TailAction close(TailCloseReason reason, std::uint32_t drainMs) noexcept
		{
			closeReason_ = reason;
			closeDrainMs_ = drainMs;
			drainStart_.reset();
			return TailAction::Close;
		}

		std::optional<std::uint32_t> drainStart_;
		TailCloseReason closeReason_ = TailCloseReason::None;
		std::uint32_t closeDrainMs_ = 0;
	};
}
