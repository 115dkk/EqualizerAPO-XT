// SPDX-License-Identifier: GPL-2.0-or-later
#include "AAudioOutput.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace eapo::session
{
namespace
{
void checked(aaudio_result_t result, const char* operation)
{
	if (result < 0)
		throw std::runtime_error(std::string(operation) + ": " + AAudio_convertResultToText(result));
}
struct Builder
{
	AAudioStreamBuilder* value = nullptr;
	Builder() { checked(AAudio_createStreamBuilder(&value), "Create output builder"); }
	~Builder() { if (value != nullptr) AAudioStreamBuilder_delete(value); }
};
}

AAudioOutput::~AAudioOutput() { stop(); }

void AAudioOutput::start(void* mapping, size_t bytes, std::wstring config,
	std::wstring wisdom, uint32_t capturePeriodFrames)
{
	if (control_.joinable() || stream_ != nullptr)
		throw std::logic_error("Audio session is already started");
	mapping_ = mapping;
	bytes_ = bytes;
	config_ = std::move(config);
	wisdom_ = std::move(wisdom);
	period_ = capturePeriodFrames;
	stop_.store(false);
	try
	{
		open();
		control_ = std::thread(&AAudioOutput::controlLoop, this);
	}
	catch (...)
	{
		close();
		throw;
	}
}

void AAudioOutput::stop() noexcept
{
	stop_.store(true, std::memory_order_release);
	if (control_.joinable())
		control_.join();
	close();
}

void AAudioOutput::open()
{
	Builder builder;
	AAudioStreamBuilder_setDirection(builder.value, AAUDIO_DIRECTION_OUTPUT);
	AAudioStreamBuilder_setUsage(builder.value, AAUDIO_USAGE_MEDIA);
	AAudioStreamBuilder_setContentType(builder.value, AAUDIO_CONTENT_TYPE_MUSIC);
	AAudioStreamBuilder_setFormat(builder.value, AAUDIO_FORMAT_PCM_FLOAT);
	AAudioStreamBuilder_setChannelCount(builder.value, 2);
	AAudioStreamBuilder_setSampleRate(builder.value, 48000);
	AAudioStreamBuilder_setPerformanceMode(builder.value, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
	AAudioStreamBuilder_setSharingMode(builder.value, AAUDIO_SHARING_MODE_SHARED);
	// Do not set allowed capture policy. The helper excludes the app UID; an
	// opt-out flag here would not prevent feedback in a reroute AudioPolicy.
	AAudioStreamBuilder_setDataCallback(builder.value, dataCallback, this);
	AAudioStreamBuilder_setErrorCallback(builder.value, errorCallback, this);

	// Discover the device burst without starting it. The engine's convolution
	// contract requires fixed blocks. Request that exact burst on the live
	// stream, not a guessed 480-frame block that adds a reblocking queue.
	checked(AAudioStreamBuilder_openStream(builder.value, &stream_), "Probe output stream");
	const int32_t requestedBlock = AAudioStream_getFramesPerBurst(stream_);
	close();
	if (requestedBlock <= 0 || requestedBlock > 32768)
		throw std::runtime_error("Output device reported an unsupported burst size");
	AAudioStreamBuilder_setFramesPerDataCallback(builder.value, requestedBlock);
	checked(AAudioStreamBuilder_openStream(builder.value, &stream_), "Open output stream");
	try
	{
		const int32_t rate = AAudioStream_getSampleRate(stream_);
		const int32_t block = AAudioStream_getFramesPerDataCallback(stream_);
		const int32_t burst = AAudioStream_getFramesPerBurst(stream_);
		const int32_t capacity = AAudioStream_getBufferCapacityInFrames(stream_);
		if (AAudioStream_getFormat(stream_) != AAUDIO_FORMAT_PCM_FLOAT
			|| AAudioStream_getChannelCount(stream_) != 2 || rate <= 0 || block <= 0
			|| burst <= 0 || capacity <= 0)
			throw std::runtime_error("Output device did not provide float stereo with fixed callbacks");
		core_.prepare(mapping_, bytes_, static_cast<uint32_t>(rate), 2,
			static_cast<uint32_t>(block), config_, wisdom_, period_);
		const int32_t initial = static_cast<int32_t>((std::min)(int64_t(capacity), int64_t(burst) * 2));
		checked(AAudioStream_setBufferSizeInFrames(stream_, initial), "Set output buffer size");
		burst_.store(burst);
		buffer_.store(AAudioStream_getBufferSizeInFrames(stream_));
		xruns_.store((std::max)(0, AAudioStream_getXRunCount(stream_)));
		callbackError_.store(AAUDIO_OK, std::memory_order_release);
		latencyMs_.store(-1);
		checked(AAudioStream_requestStart(stream_), "Start output stream");
		running_.store(true, std::memory_order_release);
	}
	catch (...)
	{
		close();
		throw;
	}
}

void AAudioOutput::close() noexcept
{
	running_.store(false, std::memory_order_release);
	if (stream_ != nullptr)
	{
		// close joins AAudio's callback machinery before core/mapping replacement.
		AAudioStream_requestStop(stream_);
		AAudioStream_close(stream_);
		stream_ = nullptr;
	}
	latencyMs_.store(-1, std::memory_order_relaxed);
}

aaudio_data_callback_result_t AAudioOutput::dataCallback(AAudioStream*, void* user,
	void* audio, int32_t frames)
{
	if (frames > 0)
	{
		auto& self = *static_cast<AAudioOutput*>(user);
		self.core_.render(static_cast<float*>(audio), static_cast<uint32_t>(frames));
	}
	return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void AAudioOutput::errorCallback(AAudioStream*, void* user, aaudio_result_t error)
{
	auto& self = *static_cast<AAudioOutput*>(user);
	self.callbackError_.store(error, std::memory_order_release);
	// The control thread polls this atomic; no mutex, wake syscall or stream
	// destruction in the callback. This covers DISCONNECTED and other failures.
}

void AAudioOutput::recordError(const std::string& error)
{
	std::lock_guard lock(errorMutex_);
	error_ = error;
}

std::string AAudioOutput::lastError() const
{
	std::lock_guard lock(errorMutex_);
	return error_;
}

void AAudioOutput::sampleOutputStats()
{
	const int32_t xruns = AAudioStream_getXRunCount(stream_);
	if (xruns > xruns_.load(std::memory_order_relaxed))
	{
		const int32_t capacity = AAudioStream_getBufferCapacityInFrames(stream_);
		const int32_t current = AAudioStream_getBufferSizeInFrames(stream_);
		const int32_t next = static_cast<int32_t>((std::min)(int64_t(capacity),
			int64_t(current) + burst_.load(std::memory_order_relaxed)));
		checked(AAudioStream_setBufferSizeInFrames(stream_, next), "Grow output buffer");
	}
	if (xruns >= 0)
		xruns_.store(xruns, std::memory_order_relaxed);
	buffer_.store(AAudioStream_getBufferSizeInFrames(stream_), std::memory_order_relaxed);
	int64_t position = 0, time = 0;
	if (AAudioStream_getTimestamp(stream_, CLOCK_MONOTONIC, &position, &time) == AAUDIO_OK)
	{
		const int64_t written = AAudioStream_getFramesWritten(stream_);
		const double presentationNs = double(time) + double(written - position)
			* (1.0e9 / AAudioStream_getSampleRate(stream_));
		latencyMs_.store((std::max)(0.0, (presentationNs - SessionCore::monotonicNs()) / 1.0e6),
			std::memory_order_relaxed);
	}
	else
		latencyMs_.store(-1, std::memory_order_relaxed);
}

void AAudioOutput::controlLoop() noexcept
{
	while (!stop_.load(std::memory_order_acquire))
	{
		try
		{
			const int32_t error = callbackError_.exchange(AAUDIO_OK, std::memory_order_acq_rel);
			if (error != AAUDIO_OK)
			{
				lastErrorCode_.store(error);
				recordError(AAudio_convertResultToText(error));
				close();
			}
			if (stream_ == nullptr)
			{
				open(); // Re-prepare on rate AND block changes, with callbacks stopped.
				reconnects_.fetch_add(1, std::memory_order_relaxed);
			}
			sampleOutputStats();
		}
		catch (const std::exception& error)
		{
			recordError(error.what());
			close();
			// Avoid a tight reopen loop while the audio service/device is absent.
			for (unsigned i = 0; i < 25 && !stop_.load(); ++i)
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		catch (...)
		{
			close();
			stop_.store(true);
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	close();
}

OutputStats AAudioOutput::stats() const noexcept
{
	OutputStats result;
	result.core = core_.stats();
	result.outputLatencyMs = latencyMs_.load(std::memory_order_relaxed);
	result.bufferFrames = buffer_.load(std::memory_order_relaxed);
	result.burstFrames = burst_.load(std::memory_order_relaxed);
	result.xruns = xruns_.load(std::memory_order_relaxed);
	result.lastError = lastErrorCode_.load(std::memory_order_relaxed);
	result.reconnects = reconnects_.load(std::memory_order_relaxed);
	result.running = running_.load(std::memory_order_acquire);
	return result;
}
}
