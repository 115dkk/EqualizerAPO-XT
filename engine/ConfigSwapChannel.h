/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <algorithm>
#include <atomic>
#include <system_error>
#include <utility>

#include "platform/PlatformTypes.h"

#ifdef _WIN32
#include "platform/windows/Win32Event.h"
#include "platform/windows/Win32Resource.h"
#else
#include <chrono>
#include <semaphore>
#include "platform/posix/ShutdownSignal.h"
#endif

// Single-owner channel between the configuration-loading worker and the
// real-time audio thread. The producer permit prevents a pending config from
// being overwritten, while the ready flag supplies the release/acquire edge
// that makes the pointed-to configuration visible on weakly ordered CPUs.
template<typename Pointer>
class ConfigSwapChannel
{
public:
#ifdef _WIN32
	ConfigSwapChannel()
		: shutdownEvent(true, false),
		  // publishPermit is a winutil::UniqueHandle, which closes the
		  // semaphore; cppcheck 2.22 sees only the raw CreateSemaphoreW.
		  // cppcheck-suppress noDestructor
		  publishPermit(CreateSemaphoreW(nullptr, 1, 1, nullptr))
	{
		if (!publishPermit)
			throw std::system_error(static_cast<int>(GetLastError()),
				std::system_category(), "CreateSemaphoreW");
	}
#else
	ConfigSwapChannel() = default;
#endif

	ConfigSwapChannel(const ConfigSwapChannel&) = delete;
	ConfigSwapChannel& operator=(const ConfigSwapChannel&) = delete;

	enum class PublishPermitResult
	{
		Acquired,
		TimedOut,
		ShuttingDown
	};

	PublishPermitResult acquirePublishPermitResult(DWORD milliseconds)
	{
#ifdef _WIN32
		HANDLE handles[2] = {shutdownEvent.get(), publishPermit.get()};
		const DWORD result = Win32Event::waitAny(2, handles, milliseconds);
		if (result == WAIT_OBJECT_0)
			return PublishPermitResult::ShuttingDown;
		if (result == WAIT_OBJECT_0 + 1)
		{
			permitHeld.store(true, std::memory_order_release);
			return PublishPermitResult::Acquired;
		}
		if (result == WAIT_TIMEOUT)
			return PublishPermitResult::TimedOut;
		throw std::system_error(static_cast<int>(GetLastError()),
			std::system_category(), "WaitForMultipleObjects");
#else
		const auto deadline = milliseconds == INFINITE
			? std::chrono::steady_clock::time_point::max()
			: std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
		while (!shutdownSignal.requested.load(std::memory_order_acquire))
		{
			const auto wait = deadline == std::chrono::steady_clock::time_point::max()
				? std::chrono::milliseconds(100)
				: (std::min)(std::chrono::milliseconds(100),
					std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()));
			if (wait.count() < 0)
				return PublishPermitResult::TimedOut;
			if (publishPermit.try_acquire_for(wait))
			{
				permitHeld.store(true, std::memory_order_release);
				return PublishPermitResult::Acquired;
			}
			if (deadline != std::chrono::steady_clock::time_point::max()
				&& std::chrono::steady_clock::now() >= deadline)
				return PublishPermitResult::TimedOut;
		}
		return PublishPermitResult::ShuttingDown;
#endif
	}

	bool acquirePublishPermit(DWORD milliseconds = INFINITE)
	{
		return acquirePublishPermitResult(milliseconds) == PublishPermitResult::Acquired;
	}

	// Safe on the RT thread: no C++ mutex, allocation, or wait.
	void releasePublishPermit() noexcept
	{
#ifdef _WIN32
		if (permitHeld.exchange(false, std::memory_order_acq_rel))
			ReleaseSemaphore(publishPermit.get(), 1, nullptr);
#else
		if (!permitHeld.exchange(false, std::memory_order_acq_rel))
			return;
		publishPermit.release();
#endif
	}

	void publish(Pointer config)
	{
		previousConfig = Pointer();
		pendingConfig = std::move(config);
		pendingReady.store(true, std::memory_order_release);
	}

	bool hasPending() const noexcept { return pendingReady.load(std::memory_order_acquire); }
	Pointer& current() noexcept { return currentConfig; }
	const Pointer& current() const noexcept { return currentConfig; }
	Pointer& pending() noexcept { return pendingConfig; }
	const Pointer& pending() const noexcept { return pendingConfig; }

	void completeTransition() noexcept
	{
		previousConfig = std::move(currentConfig);
		currentConfig = std::move(pendingConfig);
		pendingReady.store(false, std::memory_order_relaxed);
		releasePublishPermit();
	}

	void reset(Pointer seed = Pointer()) noexcept
	{
		currentConfig = std::move(seed);
		pendingConfig = Pointer();
		previousConfig = Pointer();
		if (pendingReady.exchange(false, std::memory_order_acq_rel))
			releasePublishPermit();
	}

	void shutdown() noexcept
	{
#ifdef _WIN32
		shutdownEvent.set();
#else
		shutdownSignal.requested.store(true, std::memory_order_release);
#endif
	}

	HANDLE shutdownHandle() const noexcept
	{
#ifdef _WIN32
		return shutdownEvent.get();
#else
		return const_cast<platform::posix::ShutdownSignal*>(&shutdownSignal);
#endif
	}

private:
	Pointer currentConfig;
	Pointer pendingConfig;
	Pointer previousConfig;
	std::atomic<bool> pendingReady{false};
	std::atomic<bool> permitHeld{false};
#ifdef _WIN32
	Win32Event shutdownEvent;
	winutil::UniqueHandle publishPermit;
#else
	mutable platform::posix::ShutdownSignal shutdownSignal;
	std::binary_semaphore publishPermit{1};
#endif
};
