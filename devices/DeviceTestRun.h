/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "devices/DeviceTestPlan.h"
#include "services/registry/IRegistry.h"

// Why a run ended before it reached a verdict.
enum class DeviceTestStop
{
	ComUnavailable,
	AudioRestartFailed,
	// The registry value the APO reads the pipe name from could not be
	// written or cleared.
	SetupRefused,
	// The pipe could not be read, or what came through it was not a message.
	ChannelBroken
};

namespace devicetest
{
enum class Verdict { Incomplete, Passed, Failed };

struct ChannelItem
{
	enum class Kind { Timeout, Message, Unreadable };
	Kind kind = Kind::Timeout;
	std::wstring guid;
	std::optional<DeviceTestStage> stage;
	std::optional<DeviceTestPhase> phase;
	std::wstring detail;
};

struct Channel
{
	virtual ~Channel() = default;
	virtual unsigned failedClients() const { return 0; }
	virtual ChannelItem waitUntil(std::chrono::steady_clock::time_point deadline) = 0;
};

struct ChannelFactory
{
	virtual ~ChannelFactory() = default;
	virtual std::unique_ptr<Channel> open(const std::wstring& pipeName) = 0;
};

struct AudioService
{
	virtual ~AudioService() = default;
	// Failure is reported as WideError, as by the Windows service adapter.
	virtual void restart() = 0;
};

struct Device
{
	virtual ~Device() = default;
	virtual std::wstring guid() const = 0;
	virtual std::wstring deviceName() const = 0;
	virtual std::wstring connectionName() const = 0;
	virtual DeviceTestSelection selection() const = 0;
	virtual void ask() = 0;
	virtual void setMode(DeviceTestMode mode) = 0;
	virtual bool hasOriginal(DeviceTestStage stage) const = 0;
	virtual void reinstall(bool chainPreMix, bool chainPostMix) = 0;
};

struct Control
{
	virtual ~Control() = default;
	virtual bool interrupted() const = 0;
	virtual std::uint64_t utcFileTime() const = 0;
};

struct Event
{
	enum class Kind
	{
		Restarting, Checking, Row, Unreachable, UnknownGuid, CheckFailed,
		GaveUp, SettingMode, Refused, TryingOtherConfigurations,
		Stopped, CleanupFailed, Unreadable, ClientFailures, Done
	};
	enum class FailureSite { None, StartupCleanup, Publication, Service, Parse, Channel };
	Kind kind;
	std::wstring guid;
	std::wstring detail;
	std::wstring deviceName;
	std::wstring connectionName;
	DeviceTestStage stage = DeviceTestStage::PreMix;
	DeviceTestItemStatus status = DeviceTestItemStatus::Waiting;
	DeviceTestOutcome outcome = DeviceTestOutcome::Works;
	DeviceTestMode mode = DeviceTestMode::LfxGfx;
	DeviceTestStop reason = DeviceTestStop::ChannelBroken;
	FailureSite site = FailureSite::None;
	Verdict verdict = Verdict::Incomplete;
	int count = 0;
};

struct Listener
{
	virtual ~Listener() = default;
	virtual void onEvent(const Event& event) = 0;
};

class RunActivity
{
public:
	bool active() const { return (state.load() & 1u) != 0; }
	bool stopRequested() const { return (state.load() & 2u) != 0; }
	void requestStop() { state.fetch_or(2u); }
	bool enter()
	{
		unsigned idle = 0;
		return state.compare_exchange_strong(idle, 1u);
	}
	void leave() { state.fetch_and(2u); }
private:
	// audit #566 TD-92: closing prevents new protected sections atomically
	// with observing the existing one; a sampled busy flag alone races entry.
	std::atomic<unsigned> state{0};
};

class Run
{
public:
	Run(IRegistry& registry, AudioService& service, ChannelFactory& channels,
		const std::vector<Device*>& devices, Control& control, Listener& listener, RunActivity* activity = nullptr);
	void execute();
	bool protectedSectionActive() const { return activity.active(); }
	void requestStop() { activity.requestStop(); }

private:
	RunActivity ownedActivity;
	RunActivity& activity;
	IRegistry& registry;
	AudioService& service;
	ChannelFactory& channels;
	std::vector<Device*> devices;
	Control& control;
	Listener& listener;
};
}
