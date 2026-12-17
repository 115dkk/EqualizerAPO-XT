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
#include <map>
#include <string>
#include <tuple>
#include <thread>
#include <utility>
#include <vector>
#include "services/power/ProcessorFloor.h"
#include "platform/windows/Win32Resource.h"
#include <aclapi.h>
#include "../TestDirectory.h"
#include "../TestHarness.h"

namespace
{
	using eapo::power::CoreClass;
	using eapo::power::ProcessorFloor;
	constexpr wchar_t schemeText[] = L"{01234567-1234-1234-1234-0123456789AB}";

	constexpr wchar_t secondSchemeText[] = L"{99999999-1234-1234-1234-0123456789AB}";
	std::atomic<bool> secondSchemeActive{false};

	std::optional<std::wstring> fakeScheme() noexcept
	{
		return std::wstring(secondSchemeActive.load() ? secondSchemeText : schemeText);
	}

	// The flags are atomic: the test thread sets them and the manager's control
	// thread reads them.
	struct FakePolicy final : eapo::power::IProcessorPowerPolicy
	{
		std::atomic<bool> mains{true};
		std::atomic<bool> readsFail{false};
		std::atomic<bool> writesFail{false};
		std::atomic<bool> readOnly{false};
		std::atomic<bool> storeThenFail{false};
		bool checkedWritable = false;
		bool allRaisesHadMarker = true;
		bool usedControlThread = true;
		std::thread::id caller = std::this_thread::get_id();
		std::map<std::wstring, std::array<unsigned, 2>> values{
			{schemeText, {10, 5}}, {secondSchemeText, {20, 30}}};
		std::vector<std::tuple<std::wstring, CoreClass, unsigned>> writes;
		std::wstring marker;

		bool onMains() noexcept override
		{
			usedControlThread = usedControlThread && std::this_thread::get_id() != caller;
			return mains;
		}
		std::optional<unsigned> read(const std::wstring& scheme, CoreClass target) noexcept override
		{
			const auto found = values.find(scheme);
			return readsFail || found == values.end() ? std::nullopt
				: std::optional<unsigned>(found->second[static_cast<unsigned>(target)]);
		}
		bool writable(const std::wstring&, CoreClass) noexcept override
		{
			checkedWritable = true;
			return !readOnly;
		}
		bool schemeExists(const std::wstring& scheme) noexcept override
		{
			return values.find(scheme) != values.end();
		}
		bool write(const std::wstring& scheme, CoreClass target, unsigned percent) noexcept override
		{
			const auto found = values.find(scheme);
			if (writesFail || found == values.end()) return false;
			const unsigned index = static_cast<unsigned>(target);
			if (percent > found->second[index])
			{
				std::wifstream input{std::filesystem::path(marker)};
				std::wstring savedScheme;
				unsigned savedClass = 9, savedBase = 101, savedPrevious = 101, savedWanted = 101;
				input >> savedScheme >> savedClass >> savedBase >> savedPrevious >> savedWanted;
				allRaisesHadMarker = allRaisesHadMarker && input.good()
					&& savedScheme == scheme && savedClass == index && savedWanted == percent
					&& savedPrevious == found->second[index] && savedBase <= percent;
			}
			found->second[index] = percent;
			writes.emplace_back(scheme, target, percent);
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
		explicit FloorScope(const std::wstring& mutexName = {})
		{
			secondSchemeActive.store(false);
			policy.marker = directory.trackFile(L"processor-floor.txt");
			directory.trackFile(L"processor-floor.txt.tmp");
			DeleteFileW(policy.marker.c_str());
			if (!ProcessorFloor::TestHooks::install(&policy, directory.path(), fakeScheme, true, mutexName))
				throw std::runtime_error("floor test hooks could not be installed");
		}
		~FloorScope()
		{
			ProcessorFloor::TestHooks::reset();
			directory.removeAll();
		}
		void marker(unsigned base, unsigned previous, unsigned wanted, unsigned target = 1,
			const wchar_t* scheme = schemeText)
		{
			std::wofstream output{std::filesystem::path(policy.marker)};
			output << scheme << L'\n' << target << L' ' << base << L' ' << previous << L' ' << wanted << L'\n';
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

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorGrantsOnlyWaitAndReleaseToAuthenticatedUsers)
	{
		const std::wstring name = L"Local\\EAPO.Floor.Permissions." + std::to_wstring(GetCurrentProcessId());
		FloorScope scope(name);
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		winutil::UniqueHandle mutex(OpenMutexW(READ_CONTROL, FALSE, name.c_str()));
		harness.require(static_cast<bool>(mutex), "a raised floor holds the test mutex");
		winutil::UniqueLocalPtr<void> descriptor;
		PACL dacl = nullptr;
		harness.require(GetSecurityInfo(mutex.get(), SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION,
			nullptr, nullptr, &dacl, nullptr, descriptor.put()) == ERROR_SUCCESS && dacl, "mutex DACL is readable");
		std::map<WELL_KNOWN_SID_TYPE, DWORD> rights;
		for (DWORD i = 0; i < dacl->AceCount; ++i)
		{
			void* entry = nullptr;
			harness.require(GetAce(dacl, i, &entry) != FALSE, "mutex ACE is readable");
			auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(entry);
			harness.require(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE, "mutex grants are allow ACEs");
			for (auto account : {WinAuthenticatedUserSid, WinLocalServiceSid, WinLocalSystemSid, WinBuiltinAdministratorsSid})
				if (IsWellKnownSid(&ace->SidStart, account))
					rights[account] |= ace->Mask;
		}
		harness.expectEqual(rights[WinAuthenticatedUserSid], DWORD(SYNCHRONIZE | MUTEX_MODIFY_STATE),
			"authenticated users may only wait and release");
		harness.expectEqual(rights[WinLocalServiceSid], DWORD(MUTEX_ALL_ACCESS), "LOCAL SERVICE has full access");
		harness.expectEqual(rights[WinLocalSystemSid], DWORD(MUTEX_ALL_ACCESS), "SYSTEM has full access");
		harness.expectEqual(rights[WinBuiltinAdministratorsSid], DWORD(MUTEX_ALL_ACCESS), "administrators have full access");
		harness.expectEqual(dacl->AceCount, WORD(4), "only the four specified accounts have grants");
	}

	TEST_CASE(EngineOrchestrationTests, testReadOnlyProcessorFloorClosesTheMutexBeforeAnotherHostTakesIt)
	{
		const std::wstring name = L"Local\\EAPO.Floor.ReadOnly." + std::to_wstring(GetCurrentProcessId());
		FloorScope scope(name);
		scope.policy.readOnly = true;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.require(scope.policy.checkedWritable, "the first manager checked permission to write");
		winutil::UniqueHandle second(CreateMutexW(nullptr, FALSE, name.c_str()));
		const DWORD status = GetLastError();
		harness.require(static_cast<bool>(second), "a second host can create the mutex");
		harness.expectTrue(status != ERROR_ALREADY_EXISTS, "the read-only manager closed its mutex handle");
		harness.require(WaitForSingleObject(second.get(), 0) == WAIT_OBJECT_0, "a second host can take ownership immediately");
		ReleaseMutex(second.get());
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorRaiseIdleAndLeaseRestore)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.require(static_cast<bool>(lease), "the first lease starts a control thread");
		slow(600);
		harness.expectEqual(scope.policy.values[schemeText][1], 40u, "a slow window raises one rung");
		harness.expectTrue(scope.hasMarker(), "raising persists a recovery marker");
		harness.expectTrue(scope.policy.allRaisesHadMarker, "marker is complete before the policy write");
		slow(900);
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "a very slow window jumps to 100");
		const size_t writes = scope.policy.writes.size();
		slow();
		harness.expectEqual(scope.policy.writes.size(), writes, "unchanged target causes no write");
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "idle restores the user's base");
		harness.expectFalse(scope.hasMarker(), "idle restoration removes the marker");
		slow();
		auto second = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		auto moved = std::move(lease);
		drop(moved);
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "releasing a non-last lease keeps management active");
		drop(second);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "last release restores synchronously");
		harness.expectFalse(scope.hasMarker(), "last release removes the marker");
		harness.expectTrue(scope.policy.usedControlThread, "power policy runs off the caller thread");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorStaleMarkerRecovery)
	{
		FloorScope scope;
		scope.policy.values[schemeText][1] = 80;
		scope.marker(5, 40, 80);
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "matching stale marker restores before management starts");
		harness.expectFalse(scope.hasMarker(), "recovered marker is deleted");
		slow();
		drop(lease);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "recovered base is also used on teardown");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorStaleMarkerMismatch)
	{
		for (unsigned mismatch = 0; mismatch < 3; ++mismatch)
		{
			FloorScope scope;
			scope.policy.values[schemeText][1] = 70;
			const unsigned recorded = mismatch == 0 ? 80 : 70;
			scope.marker(5, recorded, recorded, mismatch == 1 ? 0 : 1,
				mismatch == 2 ? secondSchemeText : schemeText);
			auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
			harness.expectEqual(scope.policy.values[schemeText][1], 70u, "changed value, class or scheme is never overwritten");
			harness.expectTrue(scope.policy.writes.empty(), "mismatching marker produces no write");
			harness.expectFalse(scope.hasMarker(), "mismatching marker is discarded");
		}
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorSchemeSwitchRestoresOldScheme)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		secondSchemeActive.store(true);
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "scheme switch restores the old scheme's base");
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 30u, "new scheme starts at its own base");
		harness.expectFalse(scope.hasMarker(), "old marker is removed only after restoration");
		slow(600);
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 40u, "new scheme can be managed after old restoration");
		harness.expectTrue(scope.policy.allRaisesHadMarker, "new marker contains the new scheme and its previous value");
		drop(lease);
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 30u, "new scheme restores its own base on release");
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "old scheme remains restored");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorFailedSchemeRestoreKeepsMarkerAndRetries)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		secondSchemeActive.store(true);
		scope.policy.writesFail = true;
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "failed restoration leaves the old raised value recorded");
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 30u, "new scheme is not managed before old restoration succeeds");
		harness.expectTrue(scope.hasMarker(), "failed old-scheme restoration retains its marker");
		scope.policy.writesFail = false;
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "next window retries the old scheme's restoration");
		harness.expectFalse(scope.hasMarker(), "successful retry removes the old marker");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorBatteryReleaseRestoresAcMinimum)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow(600);
		scope.policy.mains = false;
		slow();
		harness.expectEqual(scope.policy.values[schemeText][1], 40u, "slow blocks never raise the minimum on battery");
		drop(lease);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "last release restores the AC minimum even on battery");
		harness.expectFalse(scope.hasMarker(), "battery restoration removes the recovery marker");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorFailedBatteryRestoreRecoversOnNextStart)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		scope.policy.mains = false;
		scope.policy.writesFail = true;
		drop(lease);
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "failed battery restoration leaves the stored value unchanged");
		harness.expectTrue(scope.hasMarker(), "failed release retains recovery information");
		scope.policy.writesFail = false;
		auto next = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "next start recovers the AC minimum while still on battery");
		harness.expectFalse(scope.hasMarker(), "successful recovery removes the marker");
		slow();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "recovery does not enable raising on battery");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorCrashMarkerAcceptsPreviousOrWanted)
	{
		for (unsigned stored : {40u, 60u, 70u})
		{
			FloorScope scope;
			scope.policy.values[schemeText][1] = stored;
			scope.marker(5, 40, 60);
			auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
			harness.expectEqual(scope.policy.values[schemeText][1], stored == 70 ? 70u : 5u,
				"both sides of the interrupted policy write recover; an unrelated value is preserved");
			harness.expectFalse(scope.hasMarker(), "recovered or mismatching marker is removed");
			harness.expectEqual(scope.policy.writes.size(), stored == 70 ? size_t(0) : size_t(1),
				"recovery writes only a matching raised value");
		}
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorInactiveSchemeMarkerRecovery)
	{
		FloorScope scope;
		scope.policy.values[schemeText][1] = 60;
		scope.marker(5, 40, 60);
		secondSchemeActive.store(true);
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "stale marker restores its inactive scheme");
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 30u, "recovery does not transfer a base into the active scheme");
		harness.expectFalse(scope.hasMarker(), "inactive-scheme recovery removes the marker");
		harness.expectTrue(secondSchemeActive.load(), "recovering the old scheme leaves the active scheme unchanged");
		slow(600);
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 40u, "active scheme starts management from its own base");
		drop(lease);
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 30u, "active scheme retains its original baseline");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorInactiveRecoveryFailureKeepsMarker)
	{
		FloorScope scope;
		scope.policy.values[schemeText][1] = 40;
		scope.marker(5, 40, 60);
		secondSchemeActive.store(true);
		scope.policy.writesFail = true;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.expectTrue(scope.hasMarker(), "failed recovery of an inactive scheme retains the marker");
		harness.expectEqual(scope.policy.values[secondSchemeText][1], 30u, "failed recovery leaves active scheme untouched");
		scope.policy.writesFail = false;
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "recovery retries the inactive scheme on the next window");
		harness.expectFalse(scope.hasMarker(), "successful retry removes the stale marker");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorUserChangeRebases)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		scope.policy.values[schemeText][1] = 70;
		const size_t writes = scope.policy.writes.size();
		slow();
		harness.expectEqual(scope.policy.writes.size(), writes, "user edit suppresses this window's write");
		harness.expectFalse(scope.hasMarker(), "user edit invalidates our recovery marker");
		slow(600);
		harness.expectEqual(scope.policy.values[schemeText][1], 80u, "the new base skips lower rungs");
		drop(lease);
		harness.expectEqual(scope.policy.values[schemeText][1], 70u, "teardown restores the user's new base");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorPassiveBatteryReadAndOwnership)
	{
		for (unsigned failure = 0; failure < 4; ++failure)
		{
			FloorScope scope;
			scope.policy.mains = failure != 0;
			scope.policy.readsFail = failure == 1;
			scope.policy.readOnly = failure == 3;
			ProcessorFloor::TestHooks::setOwnershipAvailable(failure != 2);
			auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
			slow();
			harness.expectTrue(scope.policy.writes.empty(), "unavailable management stays passive");
			harness.expectFalse(scope.hasMarker(), "passive management creates no marker");
			scope.policy.mains = true;
			scope.policy.readsFail = false;
			scope.policy.readOnly = false;
			ProcessorFloor::TestHooks::setOwnershipAvailable(true);
			slow();
			harness.expectEqual(scope.policy.values[schemeText][1], 100u, "each window retries passive management");
		}
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorClassSwitchRestoresFirst)
	{
		FloorScope scope;
		auto first = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		slow();
		auto second = ProcessorFloor::Lease::acquire(CoreClass::Efficiency);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "class switch restores the old class immediately");
		harness.expectEqual(scope.policy.values[schemeText][0], 10u, "switch itself does not raise the new class");
		slow();
		harness.requireEqual(scope.policy.writes.size(), size_t(3), "raise, restore, then new-class raise");
		harness.expectTrue(scope.policy.writes[1] == std::make_tuple(std::wstring(schemeText), CoreClass::Performance, 5u), "old-class restoration precedes new-class write");
		harness.expectTrue(scope.policy.writes[2] == std::make_tuple(std::wstring(schemeText), CoreClass::Efficiency, 100u), "last acquisition chooses the new class");
		drop(first);
		drop(second);
		harness.expectEqual(scope.policy.values[schemeText][0], 10u, "final lease restores new-class base");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorPartiallyAppliedWriteKeepsRecovery)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		scope.policy.storeThenFail = true;
		slow();
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "a failed activation can still store the AC index");
		harness.expectTrue(scope.hasMarker(), "an unreadable failed write retains the recovery marker");
		scope.policy.storeThenFail = false;
		scope.policy.readsFail = false;
		drop(lease);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "teardown restores a partially successful write");
		harness.expectFalse(scope.hasMarker(), "successful restoration removes the marker");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorStoredButUnappliedValueIsAppliedAgain)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		scope.policy.storeThenFail = true;
		slow();
		const size_t failedWrites = scope.policy.writes.size();
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "the value is stored although applying it failed");
		// The fake also fails its reads after such a write; reading works again here.
		scope.policy.readsFail = false;
		slow();
		harness.expectTrue(scope.policy.writes.size() > failedWrites, "the next window tries to apply the stored value again");
		scope.policy.storeThenFail = false;
		scope.policy.readsFail = false;
		slow();
		const size_t appliedWrites = scope.policy.writes.size();
		slow();
		harness.expectEqual(scope.policy.writes.size(), appliedWrites, "an applied value is not written again");
		drop(lease);
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "teardown restores the base");
		harness.expectFalse(scope.hasMarker(), "restoration removes the marker");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorStoredBaseIsAppliedBeforeMarkerGoes)
	{
		FloorScope scope;
		// A restore that stored the base and then failed leaves the marker
		// with the value already back at the base.
		scope.marker(5, 5, 100);
		scope.policy.writesFail = true;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		harness.expectTrue(scope.hasMarker(), "the marker stays while the stored base cannot be applied");
		scope.policy.writesFail = false;
		ProcessorFloor::TestHooks::step();
		harness.expectFalse(scope.hasMarker(), "applying the stored base removes the marker");
		harness.expectTrue(scope.policy.writes.size() == 1
			&& scope.policy.writes.front() == std::make_tuple(std::wstring(schemeText), CoreClass::Performance, 5u),
			"recovery writes the stored base once more so the scheme is activated with it");
	}

	TEST_CASE(EngineOrchestrationTests, testProcessorFloorFailedFirstRaiseReleasesOwnership)
	{
		FloorScope scope;
		auto lease = ProcessorFloor::Lease::acquire(CoreClass::Performance);
		scope.policy.writesFail = true;
		slow();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "the failed raise stores nothing");
		harness.expectFalse(scope.hasMarker(), "a raise that stored nothing leaves no marker");
		// Another process takes the setting: had this manager kept ownership
		// after the failed raise, it would raise here without asking again.
		ProcessorFloor::TestHooks::setOwnershipAvailable(false);
		scope.policy.writesFail = false;
		slow();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "ownership was released after the failed raise");
		ProcessorFloor::TestHooks::setOwnershipAvailable(true);
		slow();
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "the raise is retried once the setting is free");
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
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "failed write leaves the baseline intact");
		scope.policy.writesFail = false;
		ProcessorFloor::noteBlock((std::numeric_limits<uint64_t>::max)(), 1);
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[schemeText][1], 100u, "large tick counts saturate rather than overflow");
		ProcessorFloor::noteBlock(1, 0);
		ProcessorFloor::TestHooks::step();
		harness.expectEqual(scope.policy.values[schemeText][1], 5u, "zero-duration samples are ignored");
		scope.policy.values[schemeText][1] = 60;
		drop(lease);
		harness.expectEqual(scope.policy.values[schemeText][1], 60u, "teardown preserves a user edit");
	}
}
