/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <functional>
#include <future>
#include <thread>
#include <memory>
#include <vector>

#include "devices/DeviceTestRun.h"
#include "services/registry/DeviceAPOInfoKeys.h"
#include "devices/DeviceTestWire.h"
#include "services/registry/RegistryPaths.h"
#include "Tests/FakeRegistry.h"
#include "../TestHarness.h"

namespace
{
using namespace devicetest;
using Kind = Event::Kind;

struct FakeControl : Control
{
	bool stop = false;
	mutable std::uint64_t now = 20000000000ULL;
	std::uint64_t utcFileTime() const override
	{
		const auto value = now;
		now += 10000000ULL;
		return value;
	}
	bool interrupted() const override { return stop; }
};

struct FakeService : AudioService
{
	int calls = 0;
	bool refuse = false;
	std::function<void()> action;
	void restart() override
	{
		++calls;
		if (action) action();
		if (refuse) throw WideError(L"restart refused");
	}
};

struct FakeDevice : Device
{
	std::wstring id = L"{a}";
	DeviceTestSelection selected;
	int asks = 0;
	bool refuse = false;
	std::vector<DeviceTestMode> installs;
	std::function<void()> asking;
	std::function<void()> installing;
	FakeDevice()
	{
		selected.installPreMix = true;
		selected.autoAdjust = true;
	}
	std::wstring guid() const override { return id; }
	std::wstring deviceName() const override { return L"device"; }
	std::wstring connectionName() const override { return L"connection"; }
	DeviceTestSelection selection() const override { return selected; }
	void ask() override { ++asks; if (asking) asking(); }
	void setMode(DeviceTestMode mode) override { selected.mode = mode; }
	bool hasOriginal(DeviceTestStage) const override { return false; }
	void reinstall(bool pre, bool post) override
	{
		selected.useOriginalApoPreMix = pre;
		selected.useOriginalApoPostMix = post;
		installs.push_back(selected.mode);
		if (installing) installing();
		if (refuse) throw WideError(L"reinstall refused");
	}
};

struct ScriptedChannel : Channel
{
	std::vector<ChannelItem> items;
	size_t next = 0;
	bool failRead = false;
	unsigned failures = 0;
	unsigned failedClients() const override { return failures; }
	ChannelItem waitUntil(std::chrono::steady_clock::time_point) override
	{
		if (failRead) throw WideError(L"read failed");
		return next < items.size() ? items[next++] : ChannelItem{};
	}
};

struct FakeChannels : ChannelFactory
{
	std::vector<std::vector<ChannelItem>> rounds;
	size_t opened = 0;
	bool failOpen = false;
	bool failRead = false;
	unsigned failures = 0;
	std::unique_ptr<Channel> open(const std::wstring&) override
	{
		if (failOpen) throw WideError(L"open failed");
		auto channel = std::make_unique<ScriptedChannel>();
		channel->failRead = failRead;
		channel->failures = failures;
		if (opened < rounds.size()) channel->items = rounds[opened];
		++opened;
		return channel;
	}
};

struct Events : Listener
{
	std::vector<Event> values;
	void onEvent(const Event& event) override { values.push_back(event); }
	const Event* find(Kind kind) const
	{
		for (const Event& event : values)
			if (event.kind == kind) return &event;
		return nullptr;
	}
};

ChannelItem answer(const std::wstring& guid)
{
	ChannelItem item;
	item.kind = ChannelItem::Kind::Message;
	item.guid = guid;
	item.stage = DeviceTestStage::PreMix;
	item.phase = DeviceTestPhase::Initialize;
	return item;
}

struct Fixture
{
	test::FakeRegistry registry;
	FakeService service;
	FakeChannels channels;
	FakeControl control;
	Events events;
	FakeDevice a;
	FakeDevice b;
	Fixture() { registry.seedKey(APP_REGPATH); b.id = L"{b}"; }
	void run(std::vector<Device*> devices)
	{
		Run run(registry, service, channels, devices, control, events);
		run.execute();
	}
};

TEST_CASE(EngineOrchestrationTests, testEveryDeviceAnswersWithoutReinstallation)
{
	Fixture f;
	f.registry.seedString(APP_REGPATH, deviceTestPipeValueName, L"stale");
	f.service.action = [&] {
		harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName), "stale registration is removed before the first restart");
	};
	f.a.asking = f.b.asking = [&] {
		harness.expect(f.registry.readValue(APP_REGPATH, deviceTestPipeValueName) == devicetest::wire::kPipeName,
			"the receiver is published before an endpoint is asked");
		harness.expectEqual(f.channels.opened, size_t(1), "the channel opens before publication");
	};
	f.channels.rounds = {{answer(L"{A}"), answer(L"{b}")}};
	f.run({&f.a, &f.b});
	const Event* done = f.events.find(Kind::Done);
	harness.expect(done && done->verdict == Verdict::Passed && done->count == 0, "every answer produces Passed with zero failures");
	harness.expect(f.a.installs.empty() && f.b.installs.empty(), "working endpoints are not reinstalled");
	harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName), "registration is removed at the end");
}

TEST_CASE(EngineOrchestrationTests, testSilentDeviceExhaustsTheLadderAndGivesUpBeforeItsRows)
{
	Fixture f;
	f.run({&f.a});
	harness.expect(f.a.installs == std::vector<DeviceTestMode>{DeviceTestMode::SfxEfx, DeviceTestMode::SfxMfx, DeviceTestMode::LfxGfx},
		"a silent LFX device tries SFX/EFX, SFX/MFX, then restores LFX/GFX");
	const Event* done = f.events.find(Kind::Done);
	harness.expect(done && done->verdict == Verdict::Failed && done->count == 1, "the silent endpoint counts once");
	const auto gaveUp = std::find_if(f.events.values.begin(), f.events.values.end(), [](const Event& e) { return e.kind == Kind::GaveUp; });
	harness.expect(gaveUp != f.events.values.end() && std::next(gaveUp) != f.events.values.end()
		&& std::next(gaveUp)->kind == Kind::Row && std::next(gaveUp)->status == DeviceTestItemStatus::Error,
		"the give-up verdict precedes that attempt's row status");
}

TEST_CASE(EngineOrchestrationTests, testRefusedReinstallRemovesOnlyThatDevice)
{
	Fixture f;
	f.a.refuse = true;
	f.channels.rounds = {{}, {answer(L"{b}")}};
	f.run({&f.a, &f.b});
	harness.expectEqual(f.a.asks, 1, "a refused endpoint is not asked again");
	harness.expectEqual(f.b.asks, 2, "another endpoint continues into the next round");
	const Event* done = f.events.find(Kind::Done);
	harness.expect(done && done->count == 1 && done->verdict == Verdict::Failed, "only the refused endpoint fails");
	harness.expect(f.events.find(Kind::Refused) != nullptr, "the refusal is reported");
}

TEST_CASE(EngineOrchestrationTests, testFailedServiceRestartStopsWithoutAVerdict)
{
	Fixture f;
	f.service.refuse = true;
	f.run({&f.a});
	const Event* stopped = f.events.find(Kind::Stopped);
	harness.expect(stopped && stopped->reason == DeviceTestStop::AudioRestartFailed, "restart failure stops with AudioRestartFailed");
	harness.expect(!f.events.find(Kind::Done) && f.a.asks == 0, "a failed restart produces no verdict and asks no device");
}

TEST_CASE(EngineOrchestrationTests, testRefusedPublicationStopsWithoutAVerdict)
{
	Fixture f;
	f.registry.failValueWrite(APP_REGPATH, deviceTestPipeValueName);
	f.run({&f.a});
	const Event* stopped = f.events.find(Kind::Stopped);
	harness.expect(stopped && stopped->reason == DeviceTestStop::SetupRefused, "publication failure stops with SetupRefused");
	harness.expect(!f.events.find(Kind::Done) && f.a.asks == 0, "a refused publication produces no verdict and asks no device");
}

TEST_CASE(EngineOrchestrationTests, testABrokenChannelStopsTheCheckWithoutRetryingOrLeavingRegistration)
{
	for (bool onOpen : {true, false})
	{
		Fixture f;
		f.channels.failOpen = onOpen;
		f.channels.failRead = !onOpen;
		f.run({&f.a});
		const Event* stopped = f.events.find(Kind::Stopped);
		harness.expect(stopped && stopped->reason == DeviceTestStop::ChannelBroken && stopped->site == Event::FailureSite::Channel
			&& stopped->detail == (onOpen ? L"open failed" : L"read failed"), "a channel failure reports its source and detail");
		harness.expect(f.a.asks == (onOpen ? 0 : 1) && f.a.installs.empty() && !f.events.find(Kind::Done),
			"a broken channel stops probing without retry or a device verdict");
		harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName)
			&& !f.registry.valueExists(APP_REGPATH, deviceTestPipeStampValueName), "a channel failure leaves no publication");
	}
}

TEST_CASE(EngineOrchestrationTests, testClientFailuresAreReportedOnlyOnceAndDoNotDiscardValidAnswers)
{
	Fixture f;
	f.channels.failures = 2;
	f.channels.rounds = {{answer(L"{a}"), answer(L"{b}")}};
	f.run({&f.a, &f.b});
	const Event* failures = f.events.find(Kind::ClientFailures);
	harness.expect(failures && failures->count == 2 && std::count_if(f.events.values.begin(), f.events.values.end(),
		[](const Event& event) { return event.kind == Kind::ClientFailures; }) == 1, "two failed clients are reported once across both replies");
	const Event* done = f.events.find(Kind::Done);
	harness.expect(done && done->verdict == Verdict::Passed && done->count == 0, "valid replies still complete the check");
}

TEST_CASE(EngineOrchestrationTests, testAnUnreachableDeviceDoesNotPreventCheckingTheNextDevice)
{
	Fixture f;
	f.a.selected.autoAdjust = false;
	f.a.asking = [] { throw WideError(L"probe failed"); };
	f.channels.rounds = {{answer(L"{b}")}};
	f.run({&f.a, &f.b});
	const Event* unreachable = f.events.find(Kind::Unreachable);
	harness.expect(unreachable && unreachable->guid == L"{a}" && unreachable->detail == L"probe failed", "the failed probe identifies the endpoint");
	const Event* done = f.events.find(Kind::Done);
	harness.expect(f.b.asks == 1 && f.b.installs.empty() && done && done->verdict == Verdict::Failed && done->count == 1,
		"the other device answers and only the unreachable device fails");
}

TEST_CASE(EngineOrchestrationTests, testAFailedPipeDeletionStillRemovesTheStampAndReportsTheDeviceVerdict)
{
	Fixture f;
	f.channels.rounds = {{answer(L"{a}")}};
	f.a.asking = [&] { f.registry.failValueWrite(APP_REGPATH, deviceTestPipeValueName); };
	f.run({&f.a});
	const Event* cleanup = f.events.find(Kind::CleanupFailed);
	harness.expect(cleanup && !cleanup->detail.empty(), "a refused deletion reports the registry error");
	harness.expect(f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName)
		&& !f.registry.valueExists(APP_REGPATH, deviceTestPipeStampValueName), "cleanup continues with the stamp after name deletion fails");
	const Event* done = f.events.find(Kind::Done);
	harness.expect(done && done->verdict == Verdict::Passed && done->count == 0, "cleanup errors do not change the device verdict");
}

TEST_CASE(EngineOrchestrationTests, testInterruptionBetweenRoundsProducesNoVerdict)
{
	Fixture f;
	f.service.action = [&] { if (f.service.calls == 2) f.control.stop = true; };
	f.run({&f.a});
	harness.expectEqual(f.a.asks, 1, "interruption between rounds prevents another probe");
	harness.expect(!f.events.find(Kind::Done), "an interrupted run has no verdict");
	harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName), "interruption removes publication");
}

TEST_CASE(EngineOrchestrationTests, testUnknownGuidDoesNotEndTheRound)
{
	Fixture f;
	f.channels.rounds = {{answer(L"{other}"), answer(L"{a}")}};
	f.run({&f.a});
	const Event* done = f.events.find(Kind::Done);
	harness.expect(f.events.find(Kind::UnknownGuid) && done && done->verdict == Verdict::Passed,
		"an unknown endpoint is reported and the round still accepts the known endpoint");
}

TEST_CASE(EngineOrchestrationTests, testUnreadableItemIsReportedBetweenValidMessages)
{
	Fixture f;
	ChannelItem empty;
	empty.kind = ChannelItem::Kind::Message;
	ChannelItem missing = empty;
	missing.guid = L"{a}";
	ChannelItem bad;
	bad.kind = ChannelItem::Kind::Unreadable;
	bad.detail = L"parser detail";
	f.a.selected.installPostMix = true;
	ChannelItem post = answer(L"{a}");
	post.stage = DeviceTestStage::PostMix;
	f.channels.rounds = {{empty, missing, answer(L"{a}"), bad, post}};
	f.run({&f.a});
	const Event* stopped = f.events.find(Kind::Stopped);
	harness.expect(f.events.find(Kind::UnknownGuid) != nullptr, "empty object remains an unknown-GUID message");
	harness.expect(stopped == nullptr, "one unreadable message does not stop the round");
	const Event* unreadable = f.events.find(Kind::Unreadable);
	harness.expect(unreadable && unreadable->detail == L"parser detail", "the malformed message detail is reported");
	const Event* done = f.events.find(Kind::Done);
	harness.expect(done && done->verdict == Verdict::Passed, "valid messages before and after malformed input complete the round");
}
TEST_CASE(EngineOrchestrationTests, testServiceRestartRemainsProtectedUntilTheServiceReturns)
{
	Fixture f;
	std::promise<void> entered;
	std::promise<void> release;
	auto ready = entered.get_future();
	auto released = release.get_future();
	f.service.action = [&] { entered.set_value(); released.wait(); };
	f.channels.rounds = {{answer(L"{a}")}};
	Run run(f.registry, f.service, f.channels, {&f.a}, f.control, f.events);
	harness.expect(!run.protectedSectionActive(), "a service section is inactive before execution");
	std::thread worker([&] { run.execute(); });
	harness.expect(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "fake restart entered");
	harness.expect(run.protectedSectionActive(), "a blocked audio restart stays protected until it returns");
	release.set_value();
	worker.join();
	harness.expect(!run.protectedSectionActive(), "the protected service section ends after restart returns");
}

TEST_CASE(EngineOrchestrationTests, testReinstallRemainsProtectedUntilTheDeviceReturns)
{
	Fixture f;
	f.a.selected.autoAdjust = false;
	std::promise<void> entered;
	std::promise<void> release;
	auto ready = entered.get_future();
	auto released = release.get_future();
	f.a.installing = [&] { entered.set_value(); released.wait(); };
	Run run(f.registry, f.service, f.channels, {&f.a}, f.control, f.events);
	harness.expect(!run.protectedSectionActive(), "a reinstall section is inactive before execution");
	std::thread worker([&] { run.execute(); });
	harness.expect(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "fake reinstall entered");
	harness.expect(run.protectedSectionActive(), "a blocked reinstall stays protected until it returns");
	release.set_value();
	worker.join();
	harness.expect(!run.protectedSectionActive(), "the protected reinstall section ends after the device returns");
}

TEST_CASE(EngineOrchestrationTests, testClosingBeforeASectionPreventsItFromStarting)
{
	Fixture f;
	Run run(f.registry, f.service, f.channels, {&f.a}, f.control, f.events);
	run.requestStop();
	run.execute();
	harness.expectEqual(f.service.calls, 0, "a close request prevents a new service restart");
	harness.expect(f.a.installs.empty() && !f.events.find(Kind::Done), "closing before execution neither reinstalls nor reports a verdict");
}

TEST_CASE(EngineOrchestrationTests, testClosingDuringRestartWaitsForItAndPreventsAnotherSection)
{
	Fixture f;
	std::promise<void> entered;
	std::promise<void> release;
	auto ready = entered.get_future();
	auto released = release.get_future();
	f.service.action = [&] { entered.set_value(); released.wait(); };
	Run run(f.registry, f.service, f.channels, {&f.a}, f.control, f.events);
	std::thread worker([&] { run.execute(); });
	harness.expect(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "restart entered before closing");
	run.requestStop();
	harness.expect(run.protectedSectionActive(), "closing does not clear the in-progress restart");
	release.set_value();
	worker.join();
	harness.expect(!run.protectedSectionActive() && f.a.asks == 0 && f.a.installs.empty(), "the completed restart is followed by cancellation, not another section");
	harness.expect(!f.events.find(Kind::Done), "closing during restart produces no verdict");
}

TEST_CASE(EngineOrchestrationTests, testPipeRegistrationAgePreservesOldWritersAndRejectsExpiredStamps)
{
	struct Case { std::optional<std::uint64_t> stamp; std::uint64_t now = 0; bool stale = false; };
	const Case cases[] = {
		{std::nullopt, 20000000000ULL, false},
		{20000000000ULL, 20000000000ULL, false},
		{14000000000ULL, 20000000000ULL, false},
		{13990000000ULL, 20000000000ULL, true},
		{26000000000ULL, 20000000000ULL, false},
		{26010000000ULL, 20000000000ULL, true},
		{0, 20000000000ULL, true},
		{18446744073709551615ULL, 0, true},
	};
	for (const auto& c : cases)
		harness.expect(wire::registrationIsStale(c.stamp, c.now) == c.stale, "stamp age follows the literal ten-minute boundaries without overflow");
}

TEST_CASE(EngineOrchestrationTests, testPublicationRefreshesBothValuesAndRemovesBothOnExit)
{
	Fixture f;
	f.registry.seedString(APP_REGPATH, deviceTestPipeValueName, L"stale");
	f.registry.seedQword(APP_REGPATH, deviceTestPipeStampValueName, 1);
	f.service.action = [&] {
		if (f.service.calls == 1)
			harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName)
				&& !f.registry.valueExists(APP_REGPATH, deviceTestPipeStampValueName), "startup removes the old name and stamp before restarting");
	};
	std::vector<std::uint64_t> stamps;
	f.a.asking = [&] {
		harness.expect(f.registry.valueExists(APP_REGPATH, deviceTestPipeStampValueName), "each probe sees the stamp beside the pipe name");
		stamps.push_back(f.registry.readQWORDValue(APP_REGPATH, deviceTestPipeStampValueName));
	};
	f.channels.rounds = {{}, {answer(L"{a}")}};
	f.run({&f.a});
	harness.expect(stamps == std::vector<std::uint64_t>{20000000000ULL, 20010000000ULL}, "publication refreshes the UTC FILETIME for every round");
	harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName)
		&& !f.registry.valueExists(APP_REGPATH, deviceTestPipeStampValueName), "completion removes both registration values");
}

TEST_CASE(EngineOrchestrationTests, testStartupRemovesAnOrphanStampWithoutAPipeName)
{
	Fixture f;
	f.registry.seedQword(APP_REGPATH, deviceTestPipeStampValueName, 1);
	f.service.refuse = true;
	f.run({&f.a});
	harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeStampValueName), "startup removes the orphan stamp even when restart fails");
}

TEST_CASE(EngineOrchestrationTests, testRefusedPipeNameDoesNotLeaveItsNewStampBehind)
{
	Fixture f;
	f.registry.failValueWrite(APP_REGPATH, deviceTestPipeValueName);
	f.run({&f.a});
	harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeStampValueName), "failure publishing the name removes the stamp already written");
	harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName), "failed publication leaves no pipe name");
}

TEST_CASE(EngineOrchestrationTests, testRefusedStampDoesNotPublishAnUnstampedPipeName)
{
	Fixture f;
	f.registry.failValueWrite(APP_REGPATH, deviceTestPipeStampValueName);
	f.run({&f.a});
	harness.expect(!f.registry.valueExists(APP_REGPATH, deviceTestPipeValueName), "stamp failure never publishes the pipe name");
	harness.expect(f.a.asks == 0 && !f.events.find(Kind::Done), "stamp failure asks no endpoint and produces no verdict");
	const Event* stopped = f.events.find(Kind::Stopped);
	harness.expect(stopped && stopped->reason == DeviceTestStop::SetupRefused, "stamp failure reports SetupRefused");
}

}
