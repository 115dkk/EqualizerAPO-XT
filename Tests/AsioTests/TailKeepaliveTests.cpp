/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <cstdint>
#include <optional>
#include <string>

#include "EqualizerAPOHost/TailKeepalivePolicy.h"
#include "../TestHarness.h"

namespace
{
	test::HarnessAccess harness;

	std::uint32_t after(std::uint32_t start, std::uint32_t elapsed)
	{
		return start + elapsed;
	}

	eapo::ipc::tail::Snapshot audibleAt(std::uint32_t time)
	{
		return {time, time};
	}

	void checkPolicy(std::uint32_t start, const char* run)
	{
		using eapo::host::TailAction;
		using eapo::host::TailCloseReason;
		using eapo::host::TailHold;
		using eapo::host::TailKeepalivePolicy;
		const auto message = [run](const char* text) { return std::string(run) + ": " + text; };

		{
			TailKeepalivePolicy policy;
			harness.expect(policy.step(false, false, start, std::nullopt) == TailAction::Stay,
				message("closed and idle stays closed"));
			harness.expect(policy.lastCloseReason() == TailCloseReason::None,
				message("a fresh policy has no close reason"));
			harness.expect(policy.step(false, true, start, std::nullopt) == TailAction::Open,
				message("another application opens a closed stream"));
			harness.expect(policy.step(true, true, start, audibleAt(start)) == TailAction::Stay,
				message("an active application keeps an open stream open"));
		}

		{
			TailKeepalivePolicy policy;
			harness.expect(policy.step(true, false, start, audibleAt(start)) == TailAction::Stay,
				message("the first inactive observation starts a drain"));
			harness.expect(policy.step(true, false, after(start, 200), audibleAt(after(start, 150))) == TailAction::Stay,
				message("a moving audible time keeps the drain open"));
			harness.expect(policy.step(true, false, after(start, 400), audibleAt(after(start, 350))) == TailAction::Stay,
				message("a later audible block extends the drain"));
			harness.expect(policy.step(true, false, after(start, 350 + TailHold::quietMs - 1), audibleAt(after(start, 350))) == TailAction::Stay,
				message("the stream stays open until the full quiet hold"));
			harness.expect(policy.step(true, false, after(start, 350 + TailHold::quietMs), audibleAt(after(start, 350))) == TailAction::Close,
				message("quiet output closes after the hold"));
			harness.expect(policy.lastCloseReason() == TailCloseReason::Quiet,
				message("quiet output reports the quiet reason"));
			harness.expectEqual(policy.lastDrainMs(), std::uint32_t(350 + TailHold::quietMs),
				message("the quiet close reports time since the application stopped"));
		}

		{
			TailKeepalivePolicy policy;
			const eapo::ipc::tail::Snapshot alreadyQuiet = audibleAt(start - 1000);
			harness.expect(policy.step(true, false, start, alreadyQuiet) == TailAction::Stay,
				message("output already quiet still starts a hold at the stop"));
			harness.expect(policy.step(true, false, after(start, TailHold::quietMs - 1), alreadyQuiet) == TailAction::Stay,
				message("already quiet output stays open just before the hold"));
			harness.expect(policy.step(true, false, after(start, TailHold::quietMs), alreadyQuiet) == TailAction::Close,
				message("already quiet output closes after the stop hold"));
			harness.expect(policy.lastCloseReason() == TailCloseReason::Quiet,
				message("already quiet output reports the quiet reason"));
			harness.expectEqual(policy.lastDrainMs(), TailHold::quietMs,
				message("already quiet output reports the quiet hold"));
		}

		{
			TailKeepalivePolicy policy;
			harness.expect(policy.step(true, false, start, std::nullopt) == TailAction::Stay,
				message("an unpublished tail starts its grace time"));
			harness.expect(policy.step(true, false, after(start, TailHold::unpublishedMs - 1), std::nullopt) == TailAction::Stay,
				message("an unpublished tail stays open through its grace time"));
			harness.expect(policy.step(true, false, after(start, TailHold::unpublishedMs), std::nullopt) == TailAction::Close,
				message("an unpublished tail closes at its limit"));
			harness.expect(policy.lastCloseReason() == TailCloseReason::Unpublished,
				message("an unpublished tail reports its reason"));
			harness.expectEqual(policy.lastDrainMs(), TailHold::unpublishedMs,
				message("an unpublished close reports its drain time"));
		}

		{
			TailKeepalivePolicy policy;
			harness.expect(policy.step(true, false, start, audibleAt(start)) == TailAction::Stay,
				message("a never-quiet tail starts a drain"));
			harness.expect(policy.step(true, false, after(start, TailHold::capMs - 1),
				audibleAt(after(start, TailHold::capMs - 1))) == TailAction::Stay,
				message("an audible tail stays open before the cap"));
			harness.expect(policy.step(true, false, after(start, TailHold::capMs),
				audibleAt(after(start, TailHold::capMs))) == TailAction::Close,
				message("an audible tail closes at the cap"));
			harness.expect(policy.lastCloseReason() == TailCloseReason::Cap,
				message("the cap takes precedence over a moving audible time"));
			harness.expectEqual(policy.lastDrainMs(), TailHold::capMs,
				message("the cap close reports the full cap"));
		}

		{
			TailKeepalivePolicy policy;
			harness.expect(policy.step(true, false, start, audibleAt(start)) == TailAction::Stay,
				message("the first stop starts a drain before an application resumes"));
			harness.expect(policy.step(true, true, after(start, 200), audibleAt(after(start, 200))) == TailAction::Stay,
				message("an application resuming cancels the drain"));
			harness.expect(policy.step(true, false, after(start, 300), audibleAt(after(start, 200))) == TailAction::Stay,
				message("a later stop starts a new drain"));
			harness.expect(policy.step(true, false, after(start, 300 + TailHold::quietMs - 1), audibleAt(after(start, 200))) == TailAction::Stay,
				message("the new drain keeps its own quiet hold"));
			harness.expect(policy.step(true, false, after(start, 300 + TailHold::quietMs), audibleAt(after(start, 200))) == TailAction::Close,
				message("the new drain closes after its own hold"));
			harness.expect(policy.lastCloseReason() == TailCloseReason::Quiet,
				message("the restarted drain reports quiet"));
			harness.expectEqual(policy.lastDrainMs(), TailHold::quietMs,
				message("the restarted drain forgets time before the resume"));
		}

		{
			// A response with a gap: the output is quiet when the application
			// stops and sound comes back 400 ms later (a pre-delay, a spaced echo).
			TailKeepalivePolicy policy;
			const auto quietBefore = audibleAt(start - 100);
			harness.expect(policy.step(true, false, start, quietBefore) == TailAction::Stay,
				message("a gap starts with the stop"));
			harness.expect(policy.step(true, false, after(start, 399), quietBefore) == TailAction::Stay,
				message("the gap does not close the stream"));
			harness.expect(policy.step(true, false, after(start, 400), audibleAt(after(start, 400))) == TailAction::Stay,
				message("sound after the gap keeps it open"));
			harness.expect(policy.step(true, false, after(start, 400 + TailHold::quietMs - 1), audibleAt(after(start, 400))) == TailAction::Stay,
				message("the hold counts from the sound after the gap"));
			harness.expect(policy.step(true, false, after(start, 400 + TailHold::quietMs), audibleAt(after(start, 400))) == TailAction::Close,
				message("it closes a full hold after the sound that followed the gap"));
		}
	}

	TEST_CASE(TailKeepaliveTests, testPolicyBeforeAndAcrossCounterWrap)
	{
		checkPolicy(10000, "ordinary counters");
		checkPolicy(UINT32_MAX - 100, "wrapping counters");
	}
}
