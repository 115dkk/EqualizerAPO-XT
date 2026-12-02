/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "runtime/concurrency/RealtimeFanOut.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <semaphore>
#include <thread>
#include <utility>
#include <vector>

#include "platform/SteadyClock.h"
#include "dsp/MxcsrGuard.h"
#include "runtime/concurrency/FanOutGovernor.h"

namespace eapo::rt
{
namespace
{
struct Team
{
	std::mutex admission;
	std::vector<std::thread> threads;
	std::vector<std::unique_ptr<std::binary_semaphore>> wake;
	std::counting_semaphore<FanOutGovernor::maximumWorkers> done{0};
	std::atomic<size_t> next{0};
	std::atomic<bool> stopping{false};
	FanOut::Task task = nullptr;
	void* context = nullptr;
	size_t count = 0;
	std::uint64_t fpState = 0;
};

std::mutex lifetimeMutex;
std::unique_ptr<Team> team;
unsigned leases = 0;
std::atomic<unsigned> workerLimit{FanOutGovernor::maximumWorkers};
std::atomic<unsigned> lastWoken{0};
std::atomic<bool> governorEnabled{true};

void worker(Team* value, unsigned workerIndex)
{
	for (;;)
	{
		value->wake[workerIndex]->acquire();
		if (value->stopping.load(std::memory_order_acquire)) return;
		restoreFpControlState(value->fpState);
		for (;;)
		{
			const size_t index = value->next.fetch_add(1, std::memory_order_relaxed);
			if (index >= value->count) break;
			value->task(value->context, index);
		}
		value->done.release();
	}
}

void startTeam()
{
	const unsigned hardware = (std::max)(2u, std::thread::hardware_concurrency());
	const unsigned count = (std::min)(workerLimit.load(std::memory_order_relaxed), hardware - 1);
	if (count == 0) return;
	auto created = std::make_unique<Team>();
	created->wake.reserve(count);
	created->threads.reserve(count);
	for (unsigned index = 0; index < count; ++index)
		created->wake.push_back(std::make_unique<std::binary_semaphore>(0));
	for (unsigned index = 0; index < count; ++index)
		created->threads.emplace_back(worker, created.get(), index);
	team = std::move(created);
}

void stopTeam()
{
	if (!team) return;
	team->stopping.store(true, std::memory_order_release);
	for (auto& wake : team->wake) (*wake).release();
	for (auto& thread : team->threads) thread.join();
	team.reset();
}

void runImpl(size_t count, FanOut::Task task, void* context, FanOutGovernor* governor) noexcept
{
	if (count == 0 || task == nullptr) { lastWoken.store(0); return; }
	Team* value = team.get();
	if (value == nullptr || !value->admission.try_lock())
	{
		lastWoken.store(0);
		for (size_t index = 0; index < count; ++index) task(context, index);
		return;
	}
	std::unique_lock admission(value->admission, std::adopt_lock);
	unsigned selected = static_cast<unsigned>((std::min)(count - 1, value->threads.size()));
	if (governor != nullptr && governorEnabled.load(std::memory_order_relaxed))
		selected = governor->plan(count, static_cast<unsigned>(value->threads.size()));
	selected = (std::min)(selected, workerLimit.load(std::memory_order_relaxed));
	lastWoken.store(selected, std::memory_order_relaxed);
	const int64_t start = platform::steadyTicks();
	value->task = task;
	value->context = context;
	value->count = count;
	value->fpState = captureFpControlState();
	value->next.store(0, std::memory_order_relaxed);
	std::atomic_thread_fence(std::memory_order_release);
	for (unsigned index = 0; index < selected; ++index) value->wake[index]->release();
	for (;;)
	{
		const size_t index = value->next.fetch_add(1, std::memory_order_relaxed);
		if (index >= count) break;
		task(context, index);
	}
	for (unsigned index = 0; index < selected; ++index) value->done.acquire();
	if (governor != nullptr)
	{
		const auto elapsed = static_cast<uint64_t>((std::max)(int64_t{1}, platform::steadyTicks() - start));
		governor->observe(elapsed, elapsed, selected, platform::steadyFrequency());
	}
}
}

FanOut::Lease::~Lease()
{
	if (!held) return;
	std::lock_guard lock(lifetimeMutex);
	if (--leases == 0) stopTeam();
}
FanOut::Lease::Lease(Lease&& other) noexcept : held(std::exchange(other.held, false)) {}
FanOut::Lease& FanOut::Lease::operator=(Lease&& other) noexcept
{
	if (this != &other)
	{
		if (held) { std::lock_guard lock(lifetimeMutex); if (--leases == 0) stopTeam(); }
		held = std::exchange(other.held, false);
	}
	return *this;
}
FanOut::Lease FanOut::Lease::acquire()
{
	std::lock_guard lock(lifetimeMutex);
	if (leases++ == 0) startTeam();
	return Lease(true);
}
void FanOut::run(size_t count, Task task, void* context) noexcept { runImpl(count, task, context, nullptr); }
void FanOut::run(size_t count, Task task, void* context, FanOutGovernor& governor) noexcept { runImpl(count, task, context, &governor); }
unsigned FanOut::workerCount() noexcept { return team ? static_cast<unsigned>(team->threads.size()) : 0; }
unsigned FanOut::lastWorkersWoken() noexcept { return lastWoken.load(std::memory_order_relaxed); }
void FanOut::setWorkerLimitForTests(unsigned limit) noexcept { workerLimit.store(limit, std::memory_order_relaxed); }
void FanOut::setGovernorEnabledForTests(bool enabled) noexcept { governorEnabled.store(enabled, std::memory_order_relaxed); }
}
