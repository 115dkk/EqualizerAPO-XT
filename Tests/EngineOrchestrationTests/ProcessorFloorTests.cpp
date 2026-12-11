/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <atomic>
#include <array>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "services/power/ProcessorFloor.h"
#include "../TestDirectory.h"
#include "../TestHarness.h"

namespace
{
	using eapo::power::CoreClass;
	using eapo::power::ProcessorFloor;
	constexpr wchar_t schemeText[] = L"{01234567-1234-1234-1234-0123456789AB}";

	std::optional<std::wstring> fakeScheme() noexcept { return std::wstring(schemeText); }

	// The flags are atomic: the test thread sets them and the manager's control
	// thread reads them.
	struct FakePolicy final : eapo::power::IProcessorPowerPolicy
	{
		std::atomic<bool> mains{true};
		std::atomic<bool> readsFail{false};
		std::atomic<bool> writesFail{false};
		bool storeThenFail = false;
		bool allRaisesHadMarker = true;
		bool usedControlThread = true;
		std::thread::id caller = std::this_thread::get_id();
		std::array<unsigned, 2> values{10, 5};
		std::vector<std::pair<CoreClass, unsigned>> writes;
		std::wstring marker;

		bool onMains() noexcept override
		{
			usedControlThread = usedControlThread && std::this_thread::get_id() != caller;
			return mains;
		}
		std::optional<unsigned> read(CoreClass target) noexcept override
		{
			return readsFail ? std::nullopt : std::optional<unsigned>(values[static_cast<unsigned>(target)]);
		}
		bool write(CoreClass target, unsigned percent) noexcept override
		{
			if (writesFail) return false;
			const unsigned index = static_cast<unsigned>(target);
			if (percent > values[index])
			{
				std::wifstream input{std::filesystem::path(marker)};
				std::wstring scheme;
				unsigned savedClass = 9, savedBase = 101, savedLast = 101;
				input >> scheme >> savedClass >> savedBase >> savedLast;
				allRaisesHadMarker = allRaisesHadMarker && input.good()
					&& scheme == schemeText && savedClass == index && savedLast == percent && savedBase <= percent;
			}
			values[index] = percent;
			writes.emplace_back(target, percent);
			if (storeThenFail)
			{
				readsFail = true;
				return false;
			}
			return true;
		}
	};

	struct FloorScope
	{
		test::TestDirectory directory{L"ProcessorFloorTests"};
		FakePolicy policy;
		FloorScope()
		{
			policy.marker = directory.trackFile(L"processor-floor.txt");
			directory.trackFile(L"processor-floor.txt.tmp");
			DeleteFileW(policy.marker.c_str());
			if (!ProcessorFloor::TestHooks::install(&policy, directory.path(), fakeScheme))
				throw std::runtime_error("floor test hooks could not be installed");
		}
		~FloorScope()
		{
			ProcessorFloor::TestHooks::reset();
			directory.removeAll();
		}
		void marker(unsigned base, unsigned last, unsigned target = 1, const wchar_t* scheme = schemeText)
		{
			std::wofstream output{std::filesystem::path(policy.marker)};
			output << scheme << L'\n' << target << L' ' << base << L' ' << last << L'\n';
		}
		bool hasMarker() const { return std::filesystem::exists(policy.marker); }
	};

	void slow(unsigned share = 900)
	{
		ProcessorFloor::noteBlock(share, 1000);
		ProcessorFloor::TestHooks::step();
	}

	// Releasing a lease is the side effect under test; a named function keeps
	// that visible (an assignment of {} reads as a dead store).
	void drop(ProcessorFloor::Lease& lease)
	{
		const ProcessorFloor::Lease released(std::move(lease));
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorRaiseIdleAndLeaseRestore)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.require(static_cast<bool>(lease), "the first lease starts a control thread");
		slow(600);
		harness.expectEqual(scope.policy.values[1], 40u, "a slow window raises one rung");
		harness.expectTrue(scope.hasMarker(), "raising persists a recovery marker");
		harness.expectTrue(scope.policy.allRaisesHadMarker, "marker is complete before the policy write");
		slow(900);
		harness.expectEqual(scope.policy.values[1], 100u, "a very slow window jumps to 100");
		const size_t writes = scope.policy.writes.size();
		slow();
		harness.expectEqual(scope.policy.writes.size(), writes, "unchanged target causes no write");
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[1], 5u, "idle restores the user's base");
		harness.expectFalse(scope.hasMarker(), "idle restoration removes the marker");
		slow();
		auto second = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		auto moved = std::move(lease);
		drop(moved);
		harness.expectEqual(scope.policy.values[1], 100u, "releasing a non-last lease keeps management active");
		drop(second);
		harness.expectEqual(scope.policy.values[1], 5u, "last release restores synchronously");
		harness.expectFalse(scope.hasMarker(), "last release removes the marker");
		harness.expectTrue(scope.policy.usedControlThread, "power policy runs off the caller thread");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorStaleMarkerRecovery)
	{
		FloorScope scope;
		scope.policy.values[1] = 80;
		scope.marker(5, 80);
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.expectEqual(scope.policy.values[1], 5u, "matching stale marker restores before management starts");
		harness.expectFalse(scope.hasMarker(), "recovered marker is deleted");
		slow();
		drop(lease);
		harness.expectEqual(scope.policy.values[1], 5u, "recovered base is also used on teardown");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorStaleMarkerMismatch)
	{
		for (unsigned mismatch = 0; mismatch < 3; ++mismatch)
		{
			FloorScope scope;
			scope.policy.values[1] = 70;
			scope.marker(5, mismatch == 0 ? 80 : 70, mismatch == 1 ? 0 : 1,
				mismatch == 2 ? L"{99999999-1234-1234-1234-0123456789AB}" : schemeText);
			auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
			harness.expectEqual(scope.policy.values[1], 70u, "changed value, class or scheme is never overwritten");
			harness.expectTrue(scope.policy.writes.empty(), "mismatching marker produces no write");
			harness.expectFalse(scope.hasMarker(), "mismatching marker is discarded");
		}
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorUserChangeRebases)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		scope.policy.values[1] = 70;
		const size_t writes = scope.policy.writes.size();
		slow();
		harness.expectEqual(scope.policy.writes.size(), writes, "user edit suppresses this window's write");
		harness.expectFalse(scope.hasMarker(), "user edit invalidates our recovery marker");
		slow(600);
		harness.expectEqual(scope.policy.values[1], 80u, "the new base skips lower rungs");
		drop(lease);
		harness.expectEqual(scope.policy.values[1], 70u, "teardown restores the user's new base");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorPassiveBatteryReadAndOwnership)
	{
		for (unsigned failure = 0; failure < 3; ++failure)
		{
			FloorScope scope;
			scope.policy.mains = failure != 0;
			scope.policy.readsFail = failure == 1;
			ProcessorFloor::TestHooks::setOwnershipAvailable(failure != 2);
			auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
			slow();
			harness.expectTrue(scope.policy.writes.empty(), "unavailable management stays passive");
			harness.expectFalse(scope.hasMarker(), "passive management creates no marker");
			scope.policy.mains = true;
			scope.policy.readsFail = false;
			ProcessorFloor::TestHooks::setOwnershipAvailable(true);
			slow();
			harness.expectEqual(scope.policy.values[1], 100u, "each window retries passive management");
		}
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorClassSwitchRestoresFirst)
	{
		FloorScope scope;
		auto first = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		auto second = ProcessorFloor::Lease::acquire(CoreClass::Efficiency);
		harness.expectEqual(scope.policy.values[1], 5u, "class switch restores the old class immediately");
		harness.expectEqual(scope.policy.values[0], 10u, "switch itself does not raise the new class");
		slow();
		harness.requireEqual(scope.policy.writes.size(), size_t(3), "raise, restore, then new-class raise");
		harness.expectTrue(scope.policy.writes[1] == std::make_pair(CoreClass::Performance, 5u), "old-class restoration precedes new-class write");
		harness.expectTrue(scope.policy.writes[2] == std::make_pair(CoreClass::Efficiency, 100u), "last acquisition chooses the new class");
		drop(first);
		drop(second);
		harness.expectEqual(scope.policy.values[0], 10u, "final lease restores new-class base");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorPartiallyAppliedWriteKeepsRecovery)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		scope.policy.storeThenFail = true;
		slow();
		harness.expectEqual(scope.policy.values[1], 100u, "a failed activation can still store the AC index");
		harness.expectTrue(scope.hasMarker(), "an unreadable failed write retains the recovery marker");
		scope.policy.storeThenFail = false;
		scope.policy.readsFail = false;
		drop(lease);
		harness.expectEqual(scope.policy.values[1], 5u, "teardown restores a partially successful write");
		harness.expectFalse(scope.hasMarker(), "successful restoration removes the marker");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorFailedWriteAndCounterOverflow)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		constexpr uint64_t budget = uint64_t(1) << 63;
		constexpr uint64_t justBelow501 = (budget / 1000) * 501 + (budget % 1000) * 501 / 1000;
		ProcessorFloor::noteBlock(justBelow501, budget);
		ProcessorFloor::TestHooks::step();
		harness.expectTrue(scope.policy.writes.empty(), "large counters preserve the integer 500-permille boundary");
		scope.policy.writesFail = true;
		slow();
		harness.expectEqual(scope.policy.values[1], 5u, "failed write leaves the baseline intact");
		scope.policy.writesFail = false;
		ProcessorFloor::noteBlock((std::numeric_limits<uint64_t>::max)(), 1);
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[1], 100u, "large tick counts saturate rather than overflow");
		ProcessorFloor::noteBlock(1, 0);
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[1], 5u, "zero-duration samples are ignored");
		scope.policy.values[1] = 60;
		drop(lease);
		harness.expectEqual(scope.policy.values[1], 60u, "teardown preserves a user edit");
	}
}
