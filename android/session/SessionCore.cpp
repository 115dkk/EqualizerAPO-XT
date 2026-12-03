// SPDX-License-Identifier: GPL-2.0-or-later
#include "SessionCore.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <time.h>

#include "engine/FilterEngine.h"
#include "filters/FilterFactoryRegistry.h"
#include "services/registry/InMemoryRegistry.h"
#include "services/registry/RegistryPaths.h"
#include "text/WideString.h"

namespace eapo::session
{
namespace
{
// FilterEngine has no load-success query. Observe its existing factory/commit
// extension rather than guessing from file existence or parsing log messages.
// The binding is only present during this session's FilterEngine construction;
// unrelated engines get an inert factory. Registration adds no config keyword,
// filter, audio work or latency. All these hooks run on configuration threads.
struct LoadBinding
{
	std::atomic<bool>* loaded = nullptr;
	std::atomic<uint64_t>* generation = nullptr;
};
thread_local LoadBinding constructingSession;

class SessionLoadObserver final : public IFilterFactory
{
public:
	SessionLoadObserver() : binding_(constructingSession) {}
	FilterVector startOfConfiguration() override
	{
		readFile_ = false;
		return {};
	}
	FilterVector startOfFile(const std::wstring&) override
	{
		readFile_ = true;
		return {};
	}
	LineOutcome createFilter(const std::wstring&, std::wstring&, std::wstring&) override
	{
		return LineOutcome::notMine();
	}
	FilterVector endOfConfiguration() override
	{
		if (binding_.loaded != nullptr)
		{
			const bool readable = readFile_;
			const LoadBinding binding = binding_;
			engine()->deferUntilConfigurationCommit([binding, readable] {
				binding.loaded->store(readable, std::memory_order_relaxed);
				binding.generation->fetch_add(1, std::memory_order_relaxed);
			});
		}
		return {};
	}
private:
	LoadBinding binding_;
	bool readFile_ = false;
};
REGISTER_FILTER_FACTORY(-1, SessionLoadObserver)

struct BindingScope
{
	BindingScope(std::atomic<bool>& loaded, std::atomic<uint64_t>& generation)
	{
		constructingSession = {&loaded, &generation};
	}
	~BindingScope() { constructingSession = {}; }
};
static_assert(std::atomic<double>::is_always_lock_free);
static_assert(std::atomic<uint64_t>::is_always_lock_free);
}

SessionCore::SessionCore() = default;
SessionCore::~SessionCore()
{
	// The watcher owns callbacks into the atomic members: join it before member
	// destruction (engine_ is declared before those members).
	engine_.reset();
}

uint64_t SessionCore::monotonicNs() noexcept
{
	timespec time{};
	clock_gettime(CLOCK_MONOTONIC, &time);
	return static_cast<uint64_t>(time.tv_sec) * 1000000000 + time.tv_nsec;
}

uint32_t SessionCore::requiredTargetFrames(uint32_t rate, uint32_t block, uint32_t period)
{
	if (rate < 8000 || rate > 384000 || block == 0 || block > 32768
		|| period == 0 || period > 48000)
		throw std::invalid_argument("Unsupported audio rate, block size or capture period");
	// At 48 kHz this is precisely block + settling headroom + capture period.
	// Below 48 kHz one output block needs more source frames; reserve those too.
	const uint32_t sourceBlock = static_cast<uint32_t>(std::ceil(block * 48000.0 / rate));
	return (std::max)(block, sourceBlock)
		+ ipc::send::SendResampler::settlingHeadroomFrames(48000) + period;
}

void SessionCore::prepare(void* mapping, size_t bytes, uint32_t rate,
	uint32_t channels, uint32_t block, const std::wstring& configDirectory,
	const std::wstring& wisdomDirectory, uint32_t period, SessionClock clock)
{
	const uint32_t target = requiredTargetFrames(rate, block, period);
	SharedRing ring;
	if (channels != 2 || !ring.attach(mapping, bytes))
		throw std::invalid_argument("Invalid shared audio ring header or output channels");
	if (ring.capacity() < uint64_t(target) * 4)
		throw std::invalid_argument("Shared audio ring needs at least four times the target fill");
	if (configDirectory.empty() || wisdomDirectory.empty())
		throw std::invalid_argument("Configuration and wisdom directories must not be empty");

	// Stop/join the old watcher before replacing its bound atomic state.
	engine_.reset();
	maxBlock_ = 0;
	configLoaded_.store(false);
	configGeneration_.store(0);
	const std::string wisdom = text::toUtf8(wisdomDirectory);
	if (setenv("EAPO_XT_FFTW_WISDOM_DIR", wisdom.c_str(), 1) != 0)
		throw std::runtime_error("Could not set the FFTW wisdom directory");
	IRegistry& registry = systemRegistry();
	registry.createKey(APP_REGPATH);
	registry.writeValue(APP_REGPATH, configPathValueName, configDirectory);

	resampler_.prepare(2, 48000, rate, ring.capacity(), target);
	resampler_.setDriftCorrection(true);
	capture_.assign(static_cast<size_t>(ring.capacity()) * 2, 0);
	dry_.assign(static_cast<size_t>(block) * 2, 0);
	wet_.assign(static_cast<size_t>(block) * 2, 0);
	{
		BindingScope binding(configLoaded_, configGeneration_);
		engine_ = std::make_unique<FilterEngine>();
	}
	EngineSetup setup{
		.host = EngineHost::AsioHost,
		.sampleRate = static_cast<float>(rate),
		.inputChannelCount = 2,
		.realChannelCount = 2,
		.outputChannelCount = 2,
		.channelMask = 3, // SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT
		.maxFrameCount = block,
		.customPath = {}, // Registry mode starts the change watcher.
		.deviceName = L"System audio",
		.connectionName = L"Android",
		.deviceGuid = {}
	};
	engine_->initialize(setup);

	ring_ = ring;
	if (!ring_.discardPending())
		throw std::invalid_argument("Shared audio ring counters changed to an invalid state");
	capturePeriod_ = period;
	targetFrames_ = target;
	bypassMix_ = bypass_.load(std::memory_order_relaxed) ? 1.0 : 0.0;
	fadeStep_ = 1.0 / (rate * 0.010);
	previousDropped_ = ring_.droppedFrames();
	ringOverruns_ = 0;
	ringFill_.store(0);
	buffered_.store(0);
	latency_.store(0);
	target_.store(target);
	rate_.store(rate);
	block_.store(block);
	underruns_.store(0);
	overruns_.store(0);
	dropped_.store(previousDropped_);
	rendered_.store(0);
	invalid_.store(0);
	resyncs_.store(0);
	staleDropped_.store(0);
	correction_.store(0);
	lastUs_.store(0);
	worstUs_.store(0);
	primed_.store(false);
	inputPeak_.store(0);
	outputPeak_.store(0);
	heldInputPeak_ = heldOutputPeak_ = 0;
	peakDecay_ = static_cast<float>(std::exp(-double(block) / rate));
	clock_ = clock;
	maxBlock_ = block;
}

void SessionCore::render(float* out, uint32_t frames) noexcept
{
	if (out == nullptr || frames == 0)
		return;
	const uint64_t start = readClock();
	if (maxBlock_ == 0 || frames > maxBlock_)
	{
		std::fill_n(out, static_cast<size_t>(frames) * 2, 0.0f);
		invalid_.fetch_add(1, std::memory_order_relaxed);
		return;
	}
	float* capture[] = {capture_.data(), capture_.data() + ring_.capacity()};
	uint64_t timestamp = 0;
	bool invalid = false;
	const uint32_t count = ring_.consume(capture, ring_.capacity(), timestamp, invalid);
	if (invalid)
		invalid_.fetch_add(1, std::memory_order_relaxed);
	// The timestamp is advisory, not a license to invent frames during a gap.
	// Clamp age to one capture period; without this a stopped producer repeatedly
	// primes an empty queue as its old timestamp recedes into the past.
	const double lead = timestamp != 0 && start > timestamp
		? (std::min)((start - timestamp) * (48000.0 / 1.0e9), double(capturePeriod_)) : 0.0;
	// The reader holds the queue plus the lead at its target. Whatever is queued
	// beyond that only makes the output late, and rate correction drains one
	// millisecond of it per second. So playback starts, and restarts after an
	// underrun, from the target; and while it plays, a queue late by more than
	// resyncExcessFrames (a callback that stalled, capture that arrived in one
	// piece after a gap) keeps its newest frames and drops the rest in one step.
	// The output was interrupted just before either case. The reader restarts
	// with a cleared history, so the new position fades in over its kernel.
	const auto queue = resampler_.stats();
	const uint64_t total = uint64_t(queue.bufferedFrames) + count;
	const uint32_t keep = static_cast<uint32_t>(std::ceil(targetFrames_ - lead));
	uint32_t skip = 0;
	if (total > keep && (!queue.primed
		|| double(total) + lead > double(targetFrames_) + resyncExcessFrames(capturePeriod_)))
	{
		const uint32_t fromCapture = (std::min)(keep, count);
		skip = count - fromCapture;
		resampler_.restartWithNewest(keep - fromCapture);
		if (queue.primed)
			resyncs_.fetch_add(1, std::memory_order_relaxed);
		staleDropped_.fetch_add(total - keep, std::memory_order_relaxed);
	}
	const float* input[] = {capture[0] + skip, capture[1] + skip};
	resampler_.push(input, count - skip);
	float inputPeak = 0;
	for (uint32_t frame = 0; frame < count; ++frame)
		inputPeak = (std::max)(inputPeak, (std::max)(std::abs(capture[0][frame]), std::abs(capture[1][frame])));
	heldInputPeak_ = (std::max)(inputPeak, heldInputPeak_ * peakDecay_);
	inputPeak_.store(heldInputPeak_, std::memory_order_relaxed);
	double* dry[] = {dry_.data(), dry_.data() + maxBlock_};
	double* wet[] = {wet_.data(), wet_.data() + maxBlock_};
	const auto status = resampler_.render(dry, frames, false, lead);
	if (status != ipc::send::SendResampler::RenderStatus::Delivered || invalid)
	{
		// Underrun can return a partial block. Feed a whole silent block to the
		// engine, but do not skip it: delays, convolution tails and swaps advance.
		std::fill_n(dry[0], frames, 0.0);
		std::fill_n(dry[1], frames, 0.0);
	}
	engine_->process(wet, dry, frames);
	const double goal = bypass_.load(std::memory_order_relaxed) ? 1.0 : 0.0;
	float outputPeak = 0;
	for (uint32_t frame = 0; frame < frames; ++frame)
	{
		bypassMix_ += std::clamp(goal - bypassMix_, -fadeStep_, fadeStep_);
		for (uint32_t channel = 0; channel < 2; ++channel)
		{
			out[frame * 2 + channel] = static_cast<float>(wet[channel][frame]
				+ bypassMix_ * (dry[channel][frame] - wet[channel][frame]));
			outputPeak = (std::max)(outputPeak, std::abs(out[frame * 2 + channel]));
		}
	}
	heldOutputPeak_ = (std::max)(outputPeak, heldOutputPeak_ * peakDecay_);
	outputPeak_.store(heldOutputPeak_, std::memory_order_relaxed);
	const auto resampled = resampler_.stats();
	const uint64_t dropped = ring_.droppedFrames();
	if (dropped != previousDropped_)
		++ringOverruns_;
	previousDropped_ = dropped;
	ringFill_.store(ring_.fill(), std::memory_order_relaxed);
	buffered_.store(resampled.bufferedFrames, std::memory_order_relaxed);
	correction_.store(resampled.correctionPpm, std::memory_order_relaxed);
	underruns_.store(resampled.underruns, std::memory_order_relaxed);
	overruns_.store(resampled.overruns + ringOverruns_, std::memory_order_relaxed);
	dropped_.store(dropped, std::memory_order_relaxed);
	primed_.store(resampled.primed, std::memory_order_relaxed);
	latency_.store(engine_->getRealLatency(), std::memory_order_relaxed);
	rendered_.fetch_add(frames, std::memory_order_relaxed);
	const double elapsed = (readClock() - start) / 1000.0;
	lastUs_.store(elapsed, std::memory_order_relaxed);
	worstUs_.store((std::max)(elapsed, worstUs_.load(std::memory_order_relaxed)), std::memory_order_relaxed);
}

SessionStats SessionCore::stats() const noexcept
{
	// Individually atomic observations, not a transaction across a callback.
	SessionStats result;
	result.ringFillFrames = ringFill_.load(std::memory_order_relaxed);
	result.correctionPpm = correction_.load(std::memory_order_relaxed);
	result.bufferedFrames = buffered_.load(std::memory_order_relaxed);
	result.underruns = underruns_.load(std::memory_order_relaxed);
	result.overruns = overruns_.load(std::memory_order_relaxed);
	result.producerDroppedFrames = dropped_.load(std::memory_order_relaxed);
	result.framesRendered = rendered_.load(std::memory_order_relaxed);
	result.engineLatencyFrames = latency_.load(std::memory_order_relaxed);
	result.lastRenderUs = lastUs_.load(std::memory_order_relaxed);
	result.worstRenderUs = worstUs_.load(std::memory_order_relaxed);
	result.configLoaded = configLoaded_.load(std::memory_order_relaxed);
	result.configGeneration = configGeneration_.load(std::memory_order_relaxed);
	result.primed = primed_.load(std::memory_order_relaxed);
	result.targetFrames = target_.load(std::memory_order_relaxed);
	result.outputSampleRate = rate_.load(std::memory_order_relaxed);
	result.maxBlockFrames = block_.load(std::memory_order_relaxed);
	result.invalidCallbacks = invalid_.load(std::memory_order_relaxed);
	result.resyncs = resyncs_.load(std::memory_order_relaxed);
	result.staleFramesDropped = staleDropped_.load(std::memory_order_relaxed);
	result.inputPeak = inputPeak_.load(std::memory_order_relaxed);
	result.outputPeak = outputPeak_.load(std::memory_order_relaxed);
	return result;
}
}
