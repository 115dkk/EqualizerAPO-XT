// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <aaudio/AAudio.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "SessionCore.h"

namespace eapo::session
{
struct OutputStats
{
	SessionStats core;
	double outputLatencyMs = -1; // Unknown until a valid presentation timestamp.
	int32_t bufferFrames = 0;
	int32_t burstFrames = 0;
	int32_t xruns = 0;
	int32_t lastError = AAUDIO_OK;
	uint64_t reconnects = 0;
	bool running = false;
};

// Owns the stream and one control thread. No stream API that stops, closes,
// opens, resizes or prepares is ever called by either AAudio callback.
class AAudioOutput
{
public:
	AAudioOutput() = default;
	~AAudioOutput();
	AAudioOutput(const AAudioOutput&) = delete;
	AAudioOutput& operator=(const AAudioOutput&) = delete;
	void start(void* mapping, size_t bytes, std::wstring configDirectory,
		std::wstring wisdomDirectory, uint32_t capturePeriodFrames);
	void stop() noexcept;
	void setBypass(bool bypass) noexcept { core_.setBypass(bypass); }
	OutputStats stats() const noexcept;
	std::string lastError() const;

private:
	static aaudio_data_callback_result_t dataCallback(AAudioStream*, void*, void*, int32_t);
	static void errorCallback(AAudioStream*, void*, aaudio_result_t);
	void open();
	void close() noexcept;
	void controlLoop() noexcept;
	void sampleOutputStats();
	void recordError(const std::string& error);

	SessionCore core_;
	AAudioStream* stream_ = nullptr; // Only the control thread, after startup.
	void* mapping_ = nullptr;
	size_t bytes_ = 0;
	std::wstring config_, wisdom_;
	uint32_t period_ = 480;
	std::thread control_;
	std::atomic<bool> stop_{false}, running_{false};
	std::atomic<int32_t> callbackError_{AAUDIO_OK}, lastErrorCode_{AAUDIO_OK};
	std::atomic<int32_t> buffer_{0}, burst_{0}, xruns_{0};
	std::atomic<double> latencyMs_{-1};
	std::atomic<uint64_t> reconnects_{0};
	mutable std::mutex errorMutex_;
	std::string error_;
};
}
