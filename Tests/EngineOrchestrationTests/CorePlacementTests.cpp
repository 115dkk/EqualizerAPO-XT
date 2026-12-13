/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifdef _WIN32
#include <windows.h>
#endif
#include <atomic>
#include <thread>
#include <vector>
#include "platform/windows/CpuTopology.h"
#include "runtime/concurrency/CorePlacement.h"
#include "../TestHarness.h"

namespace
{
	using eapo::rt::CorePlacement;
	std::atomic<unsigned> setterCalls{0};
	std::atomic<unsigned> clears{0};
	std::atomic<bool> correctIds{true};

	bool fakeSetter(const unsigned long* ids, unsigned long count) noexcept
	{
		setterCalls.fetch_add(1);
		if (count == 0)
		{
			clears.fetch_add(1);
			if (ids != nullptr) correctIds.store(false);
		}
		else if (count != 3 || ids == nullptr || ids[0] != 12 || ids[1] != 15 || ids[2] != 20)
			correctIds.store(false);
		return true;
	}

	struct PlacementScope
	{
		platform::cpu::Topology topology;
		explicit PlacementScope(platform::cpu::Topology value) : topology(std::move(value))
		{
			setterCalls.store(0);
			clears.store(0);
			correctIds.store(true);
			CorePlacement::TestHooks::install(&topology, fakeSetter);
		}
		~PlacementScope() { CorePlacement::TestHooks::install(nullptr, nullptr); }
	};

	TEST_CASE(EngineOrchestrationTests, testCpuTopologyClasses)
	{
		using platform::cpu::topologyFrom;
		const auto hybrid = topologyFrom({{12, 0}, {1, 8}, {15, 0}, {20, 0}, {99, 3}});
		harness.expectTrue(hybrid.hybrid, "multiple classes are hybrid even if their values are not 0 and 1");
		harness.expectTrue(hybrid.efficientCpuSetIds == std::vector<unsigned long>({12, 15, 20}), "only lowest-class CPU set ids are selected");
		harness.expectEqual(hybrid.efficientLogicalCount, 3u, "logical count matches the selected IDs");
		for (const auto& uniform : {topologyFrom({}), topologyFrom({{1, 4}, {8, 4}})})
		{
			harness.expectFalse(uniform.hybrid, "empty and uniform topology are not hybrid");
			harness.expectTrue(uniform.efficientCpuSetIds.empty(), "uniform topology has no restricted ids");
			harness.expectEqual(uniform.efficientLogicalCount, 0u, "uniform topology has no E-only count");
		}
	}

	TEST_CASE(EngineOrchestrationTests, testCorePlacementGenerationAndWorkers)
	{
		PlacementScope scope(platform::cpu::topologyFrom({{12, 0}, {1, 1}, {15, 0}, {20, 0}}));
		harness.expectFalse(CorePlacement::efficiencyOnly(), "placement starts off");
		harness.expectEqual(CorePlacement::workerCap(63), 63u, "off returns fallback");
		CorePlacement::setEfficiencyOnly(true);
		harness.expectTrue(CorePlacement::efficiencyOnly(), "hybrid enables E-only placement");
		harness.expectEqual(CorePlacement::workerCap(63), 2u, "one efficient logical processor is reserved for the caller");
		CorePlacement::applyToCurrentThread();
		CorePlacement::applyToCurrentThread();
		harness.expectEqual(setterCalls.load(), 1u, "unchanged generation applies once");
		std::thread other([] {
			CorePlacement::applyToCurrentThread();
			CorePlacement::applyToCurrentThread();
		});
		other.join();
		harness.expectEqual(setterCalls.load(), 2u, "each thread applies its own selection");
		CorePlacement::setEfficiencyOnly(true);
		CorePlacement::applyToCurrentThread();
		harness.expectEqual(setterCalls.load(), 3u, "new generation reapplies even the same state");
		CorePlacement::setEfficiencyOnly(false);
		CorePlacement::applyToCurrentThread();
		CorePlacement::applyToCurrentThread();
		harness.expectEqual(clears.load(), 1u, "disabling clears selection once");
		harness.expectTrue(correctIds.load(), "setter receives the exact IDs or nullptr and zero");
	}

	TEST_CASE(EngineOrchestrationTests, testCorePlacementNonHybridAndSingleEfficientCpu)
	{
		{
			PlacementScope scope(platform::cpu::topologyFrom({{1, 0}, {2, 0}}));
			CorePlacement::setEfficiencyOnly(true);
			harness.expectFalse(CorePlacement::efficiencyOnly(), "uniform CPUs ignore enable");
			harness.expectEqual(CorePlacement::workerCap(7), 7u, "uniform CPUs keep fallback");
			CorePlacement::applyToCurrentThread();
			harness.expectEqual(clears.load(), 1u, "uniform CPUs receive no restriction");
		}
		{
			PlacementScope scope(platform::cpu::topologyFrom({{1, 0}, {2, 1}}));
			CorePlacement::setEfficiencyOnly(true);
			harness.expectEqual(CorePlacement::workerCap(63), 0u, "one efficient CPU leaves no worker beside the caller");
		}
	}
#ifdef _WIN32
	// The other cases replace the system call with a fake. This one runs the
	// real binding on a real thread: turning the option off must leave the
	// thread exactly as it was, ideal processor included.
	TEST_CASE(EngineOrchestrationTests, testCorePlacementRestoresTheThread)
	{
		struct Observed
		{
			bool ran = false;
			GROUP_AFFINITY before = {}, bound = {}, after = {};
			PROCESSOR_NUMBER idealBefore = {}, idealBound = {}, idealAfter = {};
			KAFFINITY wanted = 0;
		};
		Observed observed;
		platform::cpu::Topology topology;
		std::thread worker([&] {
			const HANDLE self = GetCurrentThread();
			if (!GetThreadGroupAffinity(self, &observed.before)
				|| !GetThreadIdealProcessorEx(self, &observed.idealBefore))
				return;
			// One processor the thread may use that is not its ideal processor,
			// so the binding has to move the ideal processor.
			for (unsigned bit = 0; bit < sizeof(KAFFINITY) * 8 && observed.wanted == 0; ++bit)
				if ((observed.before.Mask & (static_cast<KAFFINITY>(1) << bit)) != 0 && bit != observed.idealBefore.Number)
					observed.wanted = static_cast<KAFFINITY>(1) << bit;
			if (observed.wanted == 0)
				return;      // one usable processor: nothing to bind away from
			topology.hybrid = true;
			topology.efficientCpuSetIds = {1};
			topology.efficientLogicalCount = 1;
			topology.efficientGroup = observed.before.Group;
			topology.efficientMask = observed.wanted;
			CorePlacement::TestHooks::install(&topology, nullptr);
			CorePlacement::setEfficiencyOnly(true);
			CorePlacement::applyToCurrentThread();
			GetThreadGroupAffinity(self, &observed.bound);
			GetThreadIdealProcessorEx(self, &observed.idealBound);
			CorePlacement::setEfficiencyOnly(false);
			CorePlacement::applyToCurrentThread();
			GetThreadGroupAffinity(self, &observed.after);
			GetThreadIdealProcessorEx(self, &observed.idealAfter);
			CorePlacement::TestHooks::install(nullptr, nullptr);
			observed.ran = true;
		});
		worker.join();
		if (!observed.ran)
			return;
		harness.expectTrue(observed.bound.Mask == observed.wanted, "the option binds the thread to the efficient processors");
		harness.expectTrue(observed.idealBound.Number != observed.idealBefore.Number,
			"binding moves the ideal processor into the mask");
		harness.expectTrue(observed.after.Mask == observed.before.Mask && observed.after.Group == observed.before.Group,
			"turning the option off restores the affinity");
		harness.expectTrue(observed.idealAfter.Number == observed.idealBefore.Number
			&& observed.idealAfter.Group == observed.idealBefore.Group,
			"turning the option off restores the ideal processor");
	}
#endif
}
