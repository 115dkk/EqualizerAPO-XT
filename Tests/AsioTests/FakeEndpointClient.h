/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <atomic>
#include <cstring>
#include <thread>
#include <utility>
#include <vector>

#include "asio/Clock.h"
#include "asio/WasapiExclusiveTarget.h"

namespace asiotest
{
	class FakeEndpointClient final : public eapo::asio::wasapi::IEndpointClient
	{
	public:
		explicit FakeEndpointClient(DWORD cadenceMs)
			: cadenceMs_(cadenceMs),
			event_(CreateEventW(nullptr, FALSE, FALSE, nullptr)), stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
			timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS))
		{
		}

		~FakeEndpointClient() override
		{
			stop();
		}

		HRESULT periodResult = S_OK;
		REFERENCE_TIME minimumPeriod = 0;
		REFERENCE_TIME defaultPeriod = 0;
		HRESULT getDevicePeriod(REFERENCE_TIME& normal, REFERENCE_TIME& minimum) noexcept override
		{
			normal = defaultPeriod;
			minimum = minimumPeriod;
			return periodResult;
		}

		HRESULT isFormatSupported(const WAVEFORMATEX* format) noexcept override
		{
			if (format == nullptr || supportedRates_.empty())
				return S_OK;
			for (unsigned rate : supportedRates_)
				if (rate == format->nSamplesPerSec)
					return S_OK;
			return AUDCLNT_E_UNSUPPORTED_FORMAT;
		}

		// The rates isFormatSupported accepts; empty (the default) accepts every rate.
		void setSupportedRates(std::vector<unsigned> rates)
		{
			supportedRates_ = std::move(rates);
		}

		HRESULT initialize(const WAVEFORMATEX* format, REFERENCE_TIME, UINT32 expectedFrames,
			UINT32& actualFrames, REFERENCE_TIME& latency) noexcept override
		{
			initializeCalls_.fetch_add(1, std::memory_order_relaxed);
			actualFrames = expectedFrames;
			latency = latency_;
			const size_t bytes = format != nullptr ? static_cast<size_t>(expectedFrames) * format->nBlockAlign : 0;
			buffer_.assign(bytes, 0);
			if (captureSampleEnabled_)
				for (size_t i = 0; i + 4 <= bytes; i += 4)
					std::memcpy(buffer_.data() + i, captureSample_, 4);
			captureFrames_ = captureSampleEnabled_ ? expectedFrames : 0;
			packetFrames_ = expectedFrames;
			rate_ = format != nullptr ? format->nSamplesPerSec : 0;
			channels_ = format != nullptr ? format->nChannels : 0;
			expectedFrames_.store(expectedFrames, std::memory_order_relaxed);
			packetsTaken_ = 0;
			if (format != nullptr && format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
				validBits_ = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format)->Samples.wValidBitsPerSample;
			return event_ && stop_ ? S_OK : E_FAIL;
		}

		void close() noexcept override
		{
			stop();
		}

		HRESULT start() noexcept override
		{
			if (!event_ || !stop_)
				return E_FAIL;
			if (ticker_.joinable())
				return S_OK;
			preparedAtStart_ = prepared_;
			epoch_ = eapo::asio::Clock::nanoseconds();
			ResetEvent(stop_.get());
			ticks_.store(0, std::memory_order_relaxed);
			packetsTaken_ = 0;
			try
			{
				ticker_ = std::thread([this] {runTicker();});
			}
			catch (...)
			{
				return E_FAIL;
			}
			startCalls_.fetch_add(1, std::memory_order_relaxed);
			return S_OK;
		}

		HRESULT stop() noexcept override
		{
			if (stop_)
				SetEvent(stop_.get());
			if (ticker_.joinable())
				ticker_.join();
			if (prepared_)
			{
				prepared_ = false;
				origin_ = releaseCalls();
				resets_++;
			}
			return S_OK;
		}

		HANDLE event() const noexcept override {return event_.get();}

		void prepareClock() noexcept override {prepared_ = true;}
		bool preparedAtStart() const noexcept {return preparedAtStart_;}
		unsigned resets() const noexcept {return resets_;}
		unsigned clockQueries() const noexcept {return clockQueries_;}
		// One queued block ahead of frame 0, then exactly one device
		// period per switch group. Timer jitter cannot change the ramp.
		void setExactClock() noexcept {exactClock_ = true;}
		void setUntimed() noexcept {untimed_ = true;}
		void setLatency(REFERENCE_TIME latency) noexcept {latency_ = latency;}

		HRESULT getClockPosition(UINT64* frames, UINT64* qpcNanos) noexcept override
		{
			if (frames == nullptr || qpcNanos == nullptr)
				return E_POINTER;
			clockQueries_++;
			if (exactClock_)
			{
				*frames = exactPeriods() * packetFrames_;
				*qpcNanos = epoch_ + *frames * 1000000000ull / rate_;
				return S_OK;
			}
			const uint64_t ticks = clock().ticks_.load(std::memory_order_acquire);
			if (ticks == 0)
				return S_FALSE;
			*frames = ticks * packetFrames_;
			*qpcNanos = clock().tickNanos(ticks - 1);
			return S_OK;
		}

		HRESULT getRenderBuffer(UINT32, BYTE** data) noexcept override
		{
			if (data == nullptr)
				return E_POINTER;
			*data = buffer_.data();
			return S_OK;
		}

		void setReleaseResults(std::vector<HRESULT> results) {releaseResults_ = std::move(results);}

		HRESULT releaseRenderBuffer(UINT32, DWORD) noexcept override
		{
			const unsigned index = releaseCalls_.fetch_add(1, std::memory_order_relaxed);
			return index < releaseResults_.size() ? releaseResults_[index] : S_OK;
		}

		void invalidateRecorder() noexcept {recorderInvalidated_.store(true, std::memory_order_relaxed);}
		bool stopped() const noexcept {return WaitForSingleObject(stop_.get(), 0) == WAIT_OBJECT_0;}

		HRESULT getNextPacketSize(UINT32* frames) noexcept override
		{
			if (recorderInvalidated_.load(std::memory_order_relaxed))
				return AUDCLNT_E_DEVICE_INVALIDATED;
			if (frames == nullptr)
				return E_POINTER;
			if (capturePackets_)
			{
				// Packets come due a whole burst at a time.
				const uint64_t ticks = clock().exactClock_ ? clock().exactPeriods() : clock().ticks_.load(std::memory_order_acquire);
				const uint64_t due = ticks / burst_ * burst_;
				// One period is all an exclusive-mode recording stream holds:
				// a packet not taken before the next is complete is gone.
				if (holdsOnePacket_ && due > packetsTaken_ + 1)
					packetsTaken_ = due - 1;
				*frames = due > packetsTaken_ ? packetFrames_ : 0;
				return S_OK;
			}
			*frames = captureFrames_;
			return S_OK;
		}

		HRESULT getCaptureBuffer(BYTE** data, UINT32* frames, DWORD* flags, UINT64* position, UINT64* qpcPosition) noexcept override
		{
			*data = buffer_.data();
			*flags = 0;
			if (capturePackets_)
			{
				// Packet k was complete at tick k and recorded over the cadence
				// before it: its first frame's time, in 100 ns units of the
				// performance counter.
				*frames = packetFrames_;
				*position = packetsTaken_ * packetFrames_;
				if (untimed_)
					*flags |= AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR;
				if (clock().exactClock_)
				{
					for (unsigned f = 0; f < packetFrames_; f++)
					{
						const float value = static_cast<float>(*position + f);
						for (unsigned c = 0; c < channels_; c++)
							std::memcpy(buffer_.data() + (f * channels_ + c) * sizeof(value), &value, sizeof(value));
					}
					if (qpcPosition != nullptr)
						*qpcPosition = (clock().epoch_ + *position * 1000000000ull / rate_) / 100;
					return S_OK;
				}
				// A burst's packets all carry the tick's time, as VB-Audio
				// Cable A stamps its bursts (#575): the moment they arrived,
				// not each packet's first frame.
				if (qpcPosition != nullptr && burst_ > 1)
					*qpcPosition = clock().tickNanos((packetsTaken_ / burst_ + 1) * burst_ - 1) / 100;
				else if (qpcPosition != nullptr)
					*qpcPosition = (clock().tickNanos(packetsTaken_) - cadenceNanos()) / 100;
				return S_OK;
			}
			*frames = captureFrames_;
			*position = 0;
			// No packet time: the follower takes the moment it saw the packet.
			if (qpcPosition != nullptr)
				*qpcPosition = 0;
			return S_OK;
		}
		HRESULT releaseCaptureBuffer(UINT32) noexcept override
		{
			if (capturePackets_)
				packetsTaken_++;
			else
				captureFrames_ = 0;
			return S_OK;
		}

		// A capture fake that delivers one packet of its expected frames per
		// tick from start() on, the way an event-driven recording endpoint
		// does, at the same cadence as a playback fake's events. The ticks
		// are counted, so a stream thread that is late finds every packet it
		// missed. Off by default: the capture fake then offers one packet per
		// initialize, as it always did.
		void setCapturePackets(bool on) noexcept
		{
			capturePackets_ = on;
		}

		// A capture fake that delivers its packets in bursts: one packet is
		// recorded per tick, but they come due `packets` at a time, every
		// `packets` ticks, the way VB-Audio Cable A delivers three 256-frame
		// packets every 16 ms whatever period it accepted. The ticks stay at
		// the playback fake's cadence, so the two still run at one rate.
		// Implies setCapturePackets(true).
		void setCaptureBurst(unsigned packets) noexcept
		{
			capturePackets_ = true;
			burst_ = packets != 0 ? packets : 1;
		}

		// A capture fake that keeps only its latest packet, as a real
		// exclusive-mode recording stream does: a stream thread that reads it
		// less often than it delivers loses what came in between, and the
		// positions of the packets it does get show the gap (#658). Off by
		// default: a late reader then finds every packet it missed.
		void setCaptureHoldsOnePacket(bool on) noexcept
		{
			holdsOnePacket_ = on;
		}

		// Takes the packets' ticks from another fake (the playback one), so
		// the two run at exactly one rate however the machine schedules their
		// timer threads. Set before the stream starts.
		void shareTicksWith(const FakeEndpointClient* source) noexcept
		{
			tickSource_ = source;
		}

		// The frames the last initialize asked for: the period the target
		// opened the endpoint with.
		unsigned expectedFrames() const noexcept {return expectedFrames_.load(std::memory_order_relaxed);}

		// The sample every captured frame carries. Set before the stream
		// opens, or between a stop and a start: an opened buffer is refilled.
		void setCaptureSample(const BYTE (&sample)[4]) noexcept
		{
			std::memcpy(captureSample_, sample, 4);
			captureSampleEnabled_ = true;
			for (size_t i = 0; i + 4 <= buffer_.size(); i += 4)
				std::memcpy(buffer_.data() + i, captureSample_, 4);
		}
		const std::vector<BYTE>& buffer() const noexcept {return buffer_;}
		unsigned validBits() const noexcept {return validBits_;}

		// Capture packets handed out since the last start; read it after the stream stopped.
		uint64_t packetsTaken() const noexcept {return packetsTaken_;}
		unsigned initializeCalls() const noexcept {return initializeCalls_.load(std::memory_order_relaxed);}
		unsigned startCalls() const noexcept {return startCalls_.load(std::memory_order_relaxed);}
		unsigned releaseCalls() const noexcept {return releaseCalls_.load(std::memory_order_relaxed);}

	private:
		uint64_t exactPeriods() const noexcept
		{
			const unsigned count = releaseCalls() - origin_;
			return count != 0 ? count - 1 : 0;
		}

		uint64_t cadenceNanos() const noexcept
		{
			return static_cast<uint64_t>(cadenceMs_) * 1000000ull;
		}

		const FakeEndpointClient& clock() const noexcept
		{
			return tickSource_ != nullptr ? *tickSource_ : *this;
		}

		// The ticker thread: one tick more, and when it came.
		void tick() noexcept
		{
			const uint64_t n = ticks_.load(std::memory_order_relaxed);
			tickTimes_[n % tickTimeSlots].store(eapo::asio::Clock::nanoseconds(), std::memory_order_relaxed);
			ticks_.store(n + 1, std::memory_order_release);
		}

		// When tick k came. A tick far behind the latest has lost its slot
		// and is placed a cadence per tick before the latest.
		uint64_t tickNanos(uint64_t k) const noexcept
		{
			const uint64_t count = ticks_.load(std::memory_order_acquire);
			if (count == 0)
				return eapo::asio::Clock::nanoseconds();
			if (count > k && count - k < tickTimeSlots / 2)
				return tickTimes_[k % tickTimeSlots].load(std::memory_order_relaxed);
			const uint64_t latest = tickTimes_[(count - 1) % tickTimeSlots].load(std::memory_order_relaxed);
			return latest - (count - 1 - k) * cadenceNanos();
		}

		void runTicker() noexcept
		{
			if (timer_ && cadenceMs_ > 0)
			{
				LARGE_INTEGER dueTime;
				dueTime.QuadPart = -static_cast<LONGLONG>(cadenceMs_) * 10000;
				if (SetWaitableTimer(timer_.get(), &dueTime, static_cast<LONG>(cadenceMs_), nullptr, nullptr, FALSE))
				{
					const HANDLE waits[] = {stop_.get(), timer_.get()};
					for (;;)
					{
						const DWORD waited = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
						if (waited == WAIT_OBJECT_0)
						{
							CancelWaitableTimer(timer_.get());
							return;
						}
						if (waited != WAIT_OBJECT_0 + 1)
							break;
						tick();
						SetEvent(event_.get());
					}
					CancelWaitableTimer(timer_.get());
				}
			}

			// CREATE_WAITABLE_TIMER_HIGH_RESOLUTION is unsupported before Windows
			// 10 version 1803. Keep the fixture usable if creation or arming fails.
			for (;;)
			{
				if (WaitForSingleObject(stop_.get(), cadenceMs_) == WAIT_OBJECT_0)
					return;
				tick();
				SetEvent(event_.get());
			}
		}

		BYTE captureSample_[4] = {};
		bool captureSampleEnabled_ = false;
		UINT32 captureFrames_ = 0;
		std::atomic<bool> recorderInvalidated_{false};
		bool capturePackets_ = false;
		bool holdsOnePacket_ = false;
		UINT32 packetFrames_ = 0;
		uint64_t burst_ = 1;
		const FakeEndpointClient* tickSource_ = nullptr;
		std::atomic<unsigned> expectedFrames_{0};
		uint64_t packetsTaken_ = 0;       // stream thread, like every capture call
		static constexpr uint64_t tickTimeSlots = 64;
		std::atomic<uint64_t> ticks_{0};
		std::atomic<uint64_t> tickTimes_[tickTimeSlots] = {};
		unsigned validBits_ = 0;
		REFERENCE_TIME latency_ = 0;
		bool prepared_ = false;
		bool preparedAtStart_ = false;
		bool exactClock_ = false;
		bool untimed_ = false;
		unsigned origin_ = 0;
		unsigned resets_ = 0;
		unsigned clockQueries_ = 0;
		unsigned channels_ = 0;
		unsigned rate_ = 0;
		uint64_t epoch_ = 0;
		DWORD cadenceMs_;
		std::vector<HRESULT> releaseResults_;
		winutil::UniqueHandle event_;
		winutil::UniqueHandle stop_;
		winutil::UniqueHandle timer_;
		std::thread ticker_;
		std::vector<BYTE> buffer_;
		std::vector<unsigned> supportedRates_;
		std::atomic<unsigned> initializeCalls_{0};
		std::atomic<unsigned> startCalls_{0};
		std::atomic<unsigned> releaseCalls_{0};
	};
}
