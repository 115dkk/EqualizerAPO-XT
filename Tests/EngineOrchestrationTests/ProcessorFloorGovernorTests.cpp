/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "services/power/ProcessorFloorGovernor.h"
#include "services/power/ProcessorPowerPolicy.h"
#include "../TestHarness.h"

namespace
{
	using eapo::power::ProcessorFloorGovernor;

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorLadderAndThresholds)
	{
		ProcessorFloorGovernor governor(5);
		harness.expectEqual(governor.current(), 5u, "starts at the user's minimum");
		for (unsigned i = 0; i < 1000; ++i)
			governor.observe({1, 500});
		harness.expectEqual(governor.current(), 5u, "light chains stay at the base");
		for (unsigned expected : {40u, 60u, 80u, 100u, 100u})
			harness.expectEqual(governor.observe({1, 501}), expected, "slow windows advance one rung");
		governor.rebase(70);
		harness.expectEqual(governor.observe({1, 800}), 80u, "base 70 skips lower levels and 800 does not jump");
		harness.expectEqual(governor.observe({1, 801}), 100u, "over 800 jumps to the top");
		governor.rebase(5);
		harness.expectEqual(governor.observe({1, 801}), 100u, "a very slow first window jumps directly");
		governor.rebase(100);
		for (unsigned i = 0; i < 40; ++i)
			governor.observe({1, 0});
		harness.expectEqual(governor.current(), 100u, "base 100 has only one rung");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorCalmAndFailedTrials)
	{
		ProcessorFloorGovernor governor(5);
		governor.observe({1, 801});
		for (unsigned wait : {15u, 30u, 60u, 120u, 240u, 240u})
		{
			for (unsigned i = 1; i < wait; ++i)
				harness.expectEqual(governor.observe({1, 399}), 100u, "no lowering before the calm deadline");
			harness.expectEqual(governor.observe({1, 399}), 80u, "the deadline tries one rung down");
			harness.expectEqual(governor.observe({1, 501}), 100u, "failed trial raises and doubles the next wait");
		}
		harness.expectEqual(governor.observe({0, 65535}), 5u, "idle immediately restores base");
		governor.observe({1, 801});
		for (unsigned i = 0; i < 15; ++i)
			governor.observe({1, 0});
		harness.expectEqual(governor.current(), 80u, "idle resets the back-off to 15");
		governor.rebase(70);
		harness.expectEqual(governor.current(), 70u, "rebase takes effect immediately");
		governor.observe({1, 501});
		for (unsigned i = 0; i < 15; ++i)
			governor.observe({1, 0});
		harness.expectEqual(governor.current(), 70u, "lowering from 80 stops at base 70");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorTrialSuccessAndBoundary)
	{
		ProcessorFloorGovernor governor(5);
		governor.observe({1, 801});
		for (unsigned i = 0; i < 15; ++i) governor.observe({1, 0});
		for (unsigned i = 0; i < 14; ++i) governor.observe({1, 400});
		harness.expectEqual(governor.observe({1, 501}), 100u, "a raise in trial window 15 still fails");
		for (unsigned i = 0; i < 30; ++i) governor.observe({1, 0});
		harness.expectEqual(governor.current(), 80u, "failed trial needed 30 calm windows");
		for (unsigned i = 0; i < 15; ++i) governor.observe({1, 400});
		for (unsigned i = 0; i < 14; ++i) governor.observe({1, 0});
		harness.expectEqual(governor.current(), 80u, "400 is not calm and successful trial resets wait");
		harness.expectEqual(governor.observe({1, 0}), 60u, "successful trial returns to 15 calm windows");
		governor.observe({1, 450});
		for (unsigned i = 0; i < 14; ++i) governor.observe({1, 0});
		harness.expectEqual(governor.current(), 60u, "middle windows reset the consecutive calm count");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorEngineTargetDecision)
	{
		using eapo::power::CoreClass;
		using eapo::power::processorFloorTarget;
		harness.expectTrue(processorFloorTarget(false, false) == CoreClass::Efficiency, "uniform CPUs use class zero");
		harness.expectTrue(processorFloorTarget(false, true) == CoreClass::Efficiency, "uniform CPUs never use the class-one setting");
		harness.expectTrue(processorFloorTarget(true, false) == CoreClass::Performance, "hybrid CPUs normally manage performance cores");
		harness.expectTrue(processorFloorTarget(true, true) == CoreClass::Efficiency, "E-core placement manages efficient cores");
	}
}
