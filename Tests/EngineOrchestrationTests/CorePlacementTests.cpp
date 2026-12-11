/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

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
}
