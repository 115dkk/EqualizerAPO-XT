/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "devices/DeviceTestRun.h"

#include <algorithm>
#include "services/registry/DeviceAPOInfoKeys.h"
#include "devices/DeviceTestWire.h"
#include "runtime/lifetime/ScopeExit.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/RegistryError.h"

namespace devicetest
{
Run::Run(IRegistry& registry, AudioService& service, ChannelFactory& channels,
	const std::vector<Device*>& devices, Control& control, Listener& listener, RunActivity* activity)
	: activity(activity ? *activity : ownedActivity), registry(registry), service(service), channels(channels), devices(devices), control(control), listener(listener)
{
}

void Run::execute()
{
	const auto interrupted = [&] { return control.interrupted() || activity.stopRequested(); };
	const auto tell = [&](Event::Kind kind) { listener.onEvent(Event{kind}); };
	const auto stop = [&](DeviceTestStop reason, Event::FailureSite site, const std::wstring& detail) {
		Event event{Event::Kind::Stopped};
		event.reason = reason;
		event.site = site;
		event.detail = detail;
		listener.onEvent(event);
	};
	const auto restart = [&] {
		try
		{
			tell(Event::Kind::Restarting);
			if (interrupted() || !activity.enter())
				return false;
			SCOPE_EXIT{activity.leave(); };
			service.restart();
			return true;
		}
		catch (const WideError& e)
		{
			stop(DeviceTestStop::AudioRestartFailed, Event::FailureSite::Service, e.getMessage());
			return false;
		}
	};
	const auto row = [&](const std::wstring& guid, DeviceTestStage stage, DeviceTestItemStatus status) {
		Event event{Event::Kind::Row};
		event.guid = guid;
		event.stage = stage;
		event.status = status;
		listener.onEvent(event);
	};
	const auto keyOf = [](std::wstring guid) {
		for (wchar_t& c : guid)
			if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
		return guid;
	};
	struct State
	{
		Device* device = nullptr;
		std::wstring guid;
		DeviceTestPlan plan;
		bool remaining = true;
	};
	std::vector<State> states;
	for (Device* device : devices)
		states.push_back({device, keyOf(device->guid()), DeviceTestPlan(device->selection())});
	const auto remaining = [&] {
		return static_cast<int>(std::count_if(states.begin(), states.end(), [](const State& state) { return state.remaining; }));
	};
	if (interrupted())
		return;
	try
	{
		// A crashed test can leave its old pipe name behind. Clear it before
		// restarting AudioSrv, so newly loaded APOs cannot contact that server
		// before this run publishes its receiver (audit #467 TD-55).
		if (registry.keyExists(APP_REGPATH))
			for (const auto* name : {deviceTestPipeValueName, deviceTestPipeStampValueName})
				if (registry.valueExists(APP_REGPATH, name))
					registry.deleteValue(APP_REGPATH, name);
	}
	catch (const RegistryError& e)
	{
		stop(DeviceTestStop::SetupRefused, Event::FailureSite::StartupCleanup, e.getMessage());
		return;
	}
	if (!restart())
		return;
	int nonWorkingDevices = 0;
	while (remaining() != 0)
	{
		if (interrupted())
			return;
		tell(Event::Kind::Checking);
		std::unique_ptr<Channel> channel;
		try
		{
			channel = channels.open(wire::kPipeName);
		}
		catch (const WideError& e)
		{
			stop(DeviceTestStop::ChannelBroken, Event::FailureSite::Channel, e.getMessage());
			return;
		}
		SCOPE_EXIT{
			for (const auto* name : {deviceTestPipeValueName, deviceTestPipeStampValueName})
			{
				try
				{
					if (registry.valueExists(APP_REGPATH, name))
						registry.deleteValue(APP_REGPATH, name);
				}
				catch (const RegistryError& e)
				{
					Event event{Event::Kind::CleanupFailed};
					event.detail = e.getMessage();
					listener.onEvent(event);
				}
			}
		};
		try
		{
			registry.writeQWORDValue(APP_REGPATH, deviceTestPipeStampValueName, control.utcFileTime());
			registry.writeValue(APP_REGPATH, deviceTestPipeValueName, wire::kPipeName);
		}
		catch (const RegistryError& e)
		{
			stop(DeviceTestStop::SetupRefused, Event::FailureSite::Publication, e.getMessage());
			return;
		}

		for (State& state : states)
		{
			if (!state.remaining)
				continue;
			if (interrupted())
				return;
			try
			{
				const auto selection = state.device->selection();
				state.plan.beginAttempt(selection);
				if (DeviceTestPlan::expectsPreMix(selection))
					row(state.guid, DeviceTestStage::PreMix, DeviceTestItemStatus::Waiting);
				if (DeviceTestPlan::expectsPostMix(selection))
					row(state.guid, DeviceTestStage::PostMix, DeviceTestItemStatus::Waiting);
				state.device->ask();
			}
			catch (const WideError& e)
			{
				Event event{Event::Kind::Unreachable};
				event.guid = state.guid;
				event.detail = e.getMessage();
				listener.onEvent(event);
			}
		}
		const auto timeout = std::chrono::steady_clock::now() + std::chrono::seconds{3};
		try
		{
			unsigned reportedFailures = 0;
			while (!interrupted())
			{
				const ChannelItem item = channel->waitUntil(timeout);
				const unsigned failures = channel->failedClients();
				if (failures != reportedFailures)
				{
					Event event{Event::Kind::ClientFailures};
					event.count = static_cast<int>(failures - reportedFailures);
					listener.onEvent(event);
					reportedFailures = failures;
				}
				if (item.kind == ChannelItem::Kind::Timeout)
					break;
				if (item.kind == ChannelItem::Kind::Unreadable)
				{
					Event event{Event::Kind::Unreadable};
					event.detail = item.detail;
					listener.onEvent(event);
					continue;
				}
				const auto found = std::find_if(states.begin(), states.end(), [&](const State& state) { return state.guid == keyOf(item.guid); });
				if (found == states.end())
				{
					// Another endpoint's APO can answer on the same pipe (an
					// app opening a stream elsewhere during the test). That is
					// not a verdict about the devices under test: note it and
					// keep waiting for theirs.
					Event event{Event::Kind::UnknownGuid};
					event.guid = item.guid;
					listener.onEvent(event);
					continue;
				}
				if (item.stage)
					if (const auto completed = found->plan.record(*item.stage, item.phase))
						row(item.guid, *completed, DeviceTestItemStatus::Success);
				if (found->plan.satisfied(found->device->selection()))
				{
					found->remaining = false;
					if (remaining() == 0)
						break;
				}
			}
		}
		catch (const WideError& e)
		{
			stop(DeviceTestStop::ChannelBroken, Event::FailureSite::Channel, e.getMessage());
			return;
		}
		if (interrupted())
			return;
		if (remaining() == 0)
			continue;
		Event failed{Event::Kind::CheckFailed};
		failed.count = remaining();
		listener.onEvent(failed);
		for (State& state : states)
		{
			if (!state.remaining)
				continue;
			if (interrupted())
				return;
			// The rows show this round against the state it was tried in,
			// so the selection is read before the mode changes.
			const auto selection = state.device->selection();
			const auto fallback = state.plan.fallBack(selection);
			if (fallback.givesUp)
			{
				state.remaining = false;
				++nonWorkingDevices;
				// The answer goes out before the rows of the attempt it
				// was read from: those rows are sent one stage at a
				// time, and a listener that pairs the first with what
				// it last heard about the other stage would see a
				// device work that did not (PR #503 review).
				Event event{Event::Kind::GaveUp};
				event.guid = state.guid;
				event.outcome = DeviceTestPlan::outcomeFor(fallback.shown, selection);
				event.mode = selection.mode;
				listener.onEvent(event);
			}
			if (DeviceTestPlan::expectsPreMix(selection))
				row(state.guid, DeviceTestStage::PreMix, DeviceTestPlan::statusFor(fallback.shown, DeviceTestStage::PreMix, selection));
			if (DeviceTestPlan::expectsPostMix(selection))
				row(state.guid, DeviceTestStage::PostMix, DeviceTestPlan::statusFor(fallback.shown, DeviceTestStage::PostMix, selection));
			Event event{Event::Kind::SettingMode};
			event.guid = state.guid;
			event.mode = fallback.mode;
			event.deviceName = state.device->deviceName();
			event.connectionName = state.device->connectionName();
			listener.onEvent(event);
			state.device->setMode(fallback.mode);
			// Which driver APO the new mode chains to depends on the
			// mode, so these are asked after it is set.
			const bool pre = state.plan.chainsOriginalApoPreMix(state.device->hasOriginal(DeviceTestStage::PreMix));
			const bool post = state.plan.chainsOriginalApoPostMix(state.device->hasOriginal(DeviceTestStage::PostMix));
			// A refused write rolls the endpoint back and throws; out of
			// QThread::run that was std::terminate for the diagnostic
			// tool itself (audit #348 TD-06). The device stops being
			// tested and counts as not working.
			try
			{
				if (interrupted() || !activity.enter())
					return;
				SCOPE_EXIT{activity.leave(); };
				state.device->reinstall(pre, post);
			}
			catch (const WideError& e)
			{
				Event refused{Event::Kind::Refused};
				refused.guid = state.guid;
				refused.detail = e.getMessage();
				listener.onEvent(refused);
				if (state.remaining)
				{
					state.remaining = false;
					++nonWorkingDevices;
				}
			}
		}
		if (remaining() != 0)
			tell(Event::Kind::TryingOtherConfigurations);
		if (!restart())
			return;
	}
	if (interrupted())
		return;
	Event done{Event::Kind::Done};
	done.count = nonWorkingDevices;
	done.verdict = nonWorkingDevices == 0 ? Verdict::Passed : Verdict::Failed;
	listener.onEvent(done);
}
}
