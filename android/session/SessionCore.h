// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "SharedRing.h"
#include "runtime/ipc/SendResampler.h"

class FilterEngine;

namespace eapo::session
{
// Optional deterministic time source. Null uses the direct CLOCK_MONOTONIC
// implementation; no std::function, allocation, lock, or virtual clock object.
// An injected clock must be nondecreasing and share the ring timestamp epoch.
struct SessionClock
{
	uint64_t (*read)(void*) noexcept = nullptr;
	void* context = nullptr; // Must outlive all render calls.
};

struct SessionStats
{
	uint32_t ringFillFrames = 0;
	double correctionPpm = 0;
	uint32_t bufferedFrames = 0;
	uint64_t underruns = 0;
	uint64_t overruns = 0;
	uint64_t producerDroppedFrames = 0;
	uint64_t framesRendered = 0;
	uint32_t engineLatencyFrames = 0;
	double lastRenderUs = 0;
	double worstRenderUs = 0;
	bool configLoaded = false; // A readable file reached a configuration commit.
	uint64_t configGeneration = 0;
	bool primed = false;
	uint32_t targetFrames = 0; // Source-rate frames, excluding the sinc delay.
	uint32_t outputSampleRate = 0;
	uint32_t maxBlockFrames = 0;
	uint64_t invalidCallbacks = 0;
	// The largest sample magnitude captured and the largest played lately: a
	// peak that falls back with a time constant of one second. No input while
	// an application plays means its sound is not reaching the capture; input
	// without output, that the engine is not delivering it.
	float inputPeak = 0;
	float outputPeak = 0;
	// Times playing audio was cut forward because the queue was late by more
	// than rate correction should drain (see SessionCore::render).
	uint64_t resyncs = 0;
	// Captured frames dropped as stale, by a resync or when playback restarted.
	uint64_t staleFramesDropped = 0;
};

// prepare/destruction require a stopped render callback. stats/setBypass may run
// concurrently with render/prepare. The mapping must outlive this object.
// Engine initial loading happens on the caller's control thread in initialize;
// subsequent loads happen on the engine's watcher, never in render.
// Load/link this library at process startup, before any FilterEngine is
// constructed: its load observer uses the engine's startup factory registry.
// The engine's POSIX ConfigSwapChannel still calls semaphore::release on swap;
// the session adds no waits/locks/syscalls to render other than clock reads, but
// a strictly syscall-free engine swap needs a change in that engine component.
class SessionCore
{
public:
	SessionCore();
	~SessionCore();
	SessionCore(const SessionCore&) = delete;
	SessionCore& operator=(const SessionCore&) = delete;

	void prepare(void* mapping, size_t mappingSize, uint32_t outputSampleRate,
		uint32_t outputChannels, uint32_t maxBlockFrames,
		const std::wstring& configDirectory, const std::wstring& wisdomDirectory,
		uint32_t capturePeriodFrames = 480, SessionClock clock = {});
	void render(float* interleavedOut, uint32_t frames) noexcept;
	void setBypass(bool bypass) noexcept { bypass_.store(bypass, std::memory_order_relaxed); }
	SessionStats stats() const noexcept;
	static uint32_t requiredTargetFrames(uint32_t outputSampleRate, uint32_t maxBlockFrames,
		uint32_t capturePeriodFrames = 480);
	// How far past its target the queue may be, in source frames, before
	// render drops the excess in one step: two capture periods. Rate correction
	// drains a millisecond of queue per second, so less than this is back at the
	// target within 20 s at the default period; a producer that delivers two
	// periods at a time stays below it.
	static uint32_t resyncExcessFrames(uint32_t capturePeriodFrames = 480) noexcept
	{
		return capturePeriodFrames * 2;
	}
	static uint64_t monotonicNs() noexcept;

private:
	uint64_t readClock() const noexcept
	{
		return clock_.read != nullptr ? clock_.read(clock_.context) : monotonicNs();
	}
	SessionClock clock_;
	SharedRing ring_;
	ipc::send::SendResampler resampler_;
	std::unique_ptr<FilterEngine> engine_;
	std::vector<float> capture_;
	std::vector<double> dry_, wet_;
	uint32_t maxBlock_ = 0;
	uint32_t capturePeriod_ = 0;
	uint32_t targetFrames_ = 0;
	double bypassMix_ = 0;
	double fadeStep_ = 0;
	uint64_t previousDropped_ = 0;
	uint64_t ringOverruns_ = 0;
	std::atomic<bool> bypass_{false};
	std::atomic<bool> configLoaded_{false};
	std::atomic<uint64_t> configGeneration_{0};
	std::atomic<uint32_t> ringFill_{0}, buffered_{0}, latency_{0}, target_{0}, rate_{0}, block_{0};
	std::atomic<uint64_t> underruns_{0}, overruns_{0}, dropped_{0}, rendered_{0}, invalid_{0};
	std::atomic<uint64_t> resyncs_{0}, staleDropped_{0};
	std::atomic<double> correction_{0}, lastUs_{0}, worstUs_{0};
	std::atomic<bool> primed_{false};
	float peakDecay_ = 1, heldInputPeak_ = 0, heldOutputPeak_ = 0;
	std::atomic<float> inputPeak_{0}, outputPeak_{0};
};
}
