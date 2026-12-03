/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The DAW stand-in shared by AsioTests and AsioProbe. It opens channels on a
	driver, answers the driver's asioMessage queries, writes a deterministic
	signal into its output buffers on every buffer switch, records what
	arrives in its input buffers, and remembers the notifications it
	received. ASIO callbacks carry no context, so one stub is live at a time.
*/

#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include <avrt.h>

#include "asio/AsioSdk.h"
#include "asio/SampleCodec.h"
#include "Tests/AsioSupport/SampleOracle.h"

namespace asiotest
{
	class HostStub
	{
	public:
		struct Options
		{
			bool supportsTimeInfo = true;
			bool supportsResetRequest = true;
			bool supportsLatenciesChanged = true;
			bool callOutputReady = false;
			bool proAudioCallback = false;   // MMCSS Pro Audio on the driver's callback thread, as a DAW does
			unsigned outputSeed = 7;      // 0 = silence
			float outputScale = 1.0f;
			long sampleType = ASIOSTInt32LSB;
			// The output signal carries more significant bits than a float32 holds;
			// needs an oracle-supported sample type, otherwise the float signal is used.
			bool fullPrecision = false;
			double sineHz = 0.0;          // > 0: a sine at outputScale on every output instead of the noise
			double sampleRate = 48000.0;  // the sine's clock
			unsigned clickIntervalFrames = 0; // > 0: eight +0.5 samples on outputs 0 and 1 at each interval
			size_t switchLogCapacity = 0;
		};

		struct SwitchLogEntry
		{
			uint64_t firstFrame = 0;
			int64_t qpc = 0;
		};

		explicit HostStub(Options options)
			: options_(options)
		{
			callbacks_.bufferSwitch = &HostStub::bufferSwitchThunk;
			callbacks_.sampleRateDidChange = &HostStub::sampleRateDidChangeThunk;
			callbacks_.asioMessage = &HostStub::asioMessageThunk;
			callbacks_.bufferSwitchTimeInfo = &HostStub::bufferSwitchTimeInfoThunk;
			eapo::asio::findSampleCodec(options.sampleType, codec_);
			switchLog_.resize(options.switchLogCapacity);
			if (options.switchLogCapacity > 0)
			{
				LARGE_INTEGER frequency = {};
				if (QueryPerformanceFrequency(&frequency))
					qpcFrequency_ = frequency.QuadPart;
			}
			current_ = this;
		}

		~HostStub()
		{
			if (current_ == this)
				current_ = nullptr;
		}

		HostStub(const HostStub&) = delete;
		HostStub& operator=(const HostStub&) = delete;

		// Chooses the channels to open; createBuffers() then hands the
		// resulting infos to the driver.
		void openChannels(long inputs, long outputs)
		{
			infos_.clear();
			for (long i = 0; i < inputs; i++)
			{
				ASIOBufferInfo info = {};
				info.isInput = ASIOTrue;
				info.channelNum = i;
				infos_.push_back(info);
			}
			for (long i = 0; i < outputs; i++)
			{
				ASIOBufferInfo info = {};
				info.isInput = ASIOFalse;
				info.channelNum = i;
				infos_.push_back(info);
			}
		}

		void openChannelList(const std::vector<long>& inputs, const std::vector<long>& outputs)
		{
			infos_.clear();
			for (long i : inputs)
			{
				ASIOBufferInfo info = {};
				info.isInput = ASIOTrue;
				info.channelNum = i;
				infos_.push_back(info);
			}
			for (long i : outputs)
			{
				ASIOBufferInfo info = {};
				info.isInput = ASIOFalse;
				info.channelNum = i;
				infos_.push_back(info);
			}
		}

		ASIOError createBuffers(IASIO* driver, long frames)
		{
			driver_ = driver;
			frames_ = frames;
			outputPosition_ = 0;
			switchLogCount_ = 0;
			switchLogOverflow_ = 0;
			inputRecords_.assign(infos_.size(), std::vector<unsigned char>());
			if (options_.clickIntervalFrames > 0 || options_.switchLogCapacity > 0)
				outputSamples_.assign(frames > 0 ? static_cast<size_t>(frames) : 0, 0.0);
			else
				outputSamples_.clear();
			if (options_.fullPrecision && oracle::supported(options_.sampleType))
				outputValues_.assign(frames > 0 ? static_cast<size_t>(frames) : 0, 0.0);
			else
				outputValues_.clear();
			return driver->createBuffers(infos_.data(), static_cast<long>(infos_.size()), frames, &callbacks_);
		}

		ASIOError disposeBuffers()
		{
			return driver_ != nullptr ? driver_->disposeBuffers() : ASE_InvalidMode;
		}

		// What the host would have written: channel c, sample n from the
		// first switch, before the codec.
		float outputSample(long channel, uint64_t sampleIndex) const noexcept
		{
			if (options_.clickIntervalFrames > 0)
			{
				if (channel > 1 || sampleIndex < options_.clickIntervalFrames)
					return 0.0f;
				return sampleIndex % options_.clickIntervalFrames < 8 ? 0.5f : 0.0f;
			}
			if (options_.sineHz > 0.0)
				return static_cast<float>(std::sin(6.283185307179586 * options_.sineHz * static_cast<double>(sampleIndex) / options_.sampleRate)) * options_.outputScale;
			if (options_.outputSeed == 0)
				return 0.0f;
			uint32_t state = (options_.outputSeed + 3u) * 2246822519u + static_cast<uint32_t>(channel + 1) * 2654435761u;
			state ^= static_cast<uint32_t>(sampleIndex * 3266489917u);
			state = state * 1664525u + 1013904223u;
			state ^= state >> 15;
			state = state * 1664525u + 1013904223u;
			return static_cast<float>(static_cast<int32_t>(state)) * (0.5f / 2147483648.0f) * options_.outputScale;
		}

		// The signal as a double: channel c, sample n from the first switch,
		// before the buffer's sample type.
		double outputValue(long channel, uint64_t sampleIndex) const noexcept
		{
			if (!options_.fullPrecision || options_.clickIntervalFrames > 0 || options_.sineHz > 0.0)
				return static_cast<double>(outputSample(channel, sampleIndex));
			if (options_.outputSeed == 0)
				return 0.0;
			uint32_t state = (options_.outputSeed + 3u) * 2246822519u + static_cast<uint32_t>(channel + 1) * 2654435761u;
			state ^= static_cast<uint32_t>(sampleIndex * 3266489917u);
			state = state * 1664525u + 1013904223u;
			state ^= state >> 15;
			state = state * 1664525u + 1013904223u;      // the high word: what outputSample() scales
			uint32_t low = (state ^ 0x9e3779b9u) * 1664525u + 1013904223u;
			low ^= low >> 13;
			low = low * 1664525u + 1013904223u;
			const int64_t wide = static_cast<int64_t>(static_cast<int32_t>(state)) * 2097152
				+ static_cast<int64_t>(low >> 11);
			return static_cast<double>(wide) * (1.0 / 9007199254740992.0) * static_cast<double>(options_.outputScale);
		}

		// The bytes that arrived in one opened input (index into the
		// input list given to openChannels).
		const std::vector<unsigned char>& inputRecord(size_t openedInput) const
		{
			return inputRecords_[openedInput];
		}

		unsigned long switches() const noexcept {return switches_.load(std::memory_order_relaxed);}
		unsigned long timeInfoSwitches() const noexcept {return timeInfoSwitches_;}
		unsigned long resetRequests() const noexcept {return resetRequests_.load(std::memory_order_relaxed);}
		unsigned long latencyChanges() const noexcept {return latencyChanges_.load(std::memory_order_relaxed);}
		double lastRateChange() const noexcept {return lastRateChange_;}
		unsigned long rateChanges() const noexcept {return rateChanges_;}
		const std::vector<ASIOBufferInfo>& infos() const noexcept {return infos_;}
		const std::vector<SwitchLogEntry>& switchLog() const noexcept {return switchLog_;}
		size_t switchLogCount() const noexcept {return switchLogCount_;}
		size_t switchLogOverflow() const noexcept {return switchLogOverflow_;}
		int64_t qpcFrequency() const noexcept {return qpcFrequency_;}
		ASIOCallbacks* callbacks() noexcept {return &callbacks_;}
		const ASIOTime& lastTimeInfo() const noexcept {return lastTimeInfo_;}

		// Optional: something to run inside every switch (a test stopping
		// the driver from the callback, for instance).
		void (*onSwitch)(HostStub&, long index) = nullptr;

	private:
		static HostStub* current_;

		static void bufferSwitchThunk(long index, ASIOBool direct)
		{
			if (current_ != nullptr)
				current_->onBufferSwitch(index, direct, false);
		}

		static ASIOTime* bufferSwitchTimeInfoThunk(ASIOTime* params, long index, ASIOBool direct)
		{
			if (current_ != nullptr)
			{
				if (params != nullptr)
					current_->lastTimeInfo_ = *params;
				current_->onBufferSwitch(index, direct, true);
			}
			return params;
		}

		static void sampleRateDidChangeThunk(ASIOSampleRate rate)
		{
			if (current_ != nullptr)
			{
				current_->rateChanges_++;
				current_->lastRateChange_ = rate;
			}
		}

		static long asioMessageThunk(long selector, long value, void*, double*)
		{
			if (current_ == nullptr)
				return 0;
			return current_->onAsioMessage(selector, value);
		}

		long onAsioMessage(long selector, long value)
		{
			switch (selector)
			{
			case kAsioSelectorSupported:
				if (value == kAsioSupportsTimeInfo)
					return options_.supportsTimeInfo ? 1 : 0;
				if (value == kAsioResetRequest)
					return options_.supportsResetRequest ? 1 : 0;
				if (value == kAsioLatenciesChanged)
					return options_.supportsLatenciesChanged ? 1 : 0;
				if (value == kAsioEngineVersion)
					return 1;
				return 0;
			case kAsioEngineVersion:
				return 2;
			case kAsioSupportsTimeInfo:
				return options_.supportsTimeInfo ? 1 : 0;
			case kAsioResetRequest:
				resetRequests_.fetch_add(1, std::memory_order_relaxed);
				return options_.supportsResetRequest ? 1 : 0;
			case kAsioLatenciesChanged:
				latencyChanges_.fetch_add(1, std::memory_order_relaxed);
				return 1;
			default:
				return 0;
			}
		}

		void onBufferSwitch(long index, ASIOBool, bool timeInfo)
		{
			if (!switchLog_.empty())
			{
				LARGE_INTEGER now = {};
				QueryPerformanceCounter(&now);
				if (switchLogCount_ < switchLog_.size())
				{
					switchLog_[switchLogCount_].firstFrame = outputPosition_;
					switchLog_[switchLogCount_].qpc = now.QuadPart;
					switchLogCount_++;
				}
				else
				{
					switchLogOverflow_++;
				}
			}
			const unsigned long switchCount = switches_.fetch_add(1, std::memory_order_relaxed) + 1;
			if (timeInfo)
				timeInfoSwitches_++;
			if (options_.proAudioCallback && switchCount == 1)
			{
				DWORD taskIndex = 0;
				HANDLE task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
				if (task != nullptr)
					AvSetMmThreadPriority(task, AVRT_PRIORITY_CRITICAL);
				else      // MMCSS off (SystemResponsiveness 100): what the engine host falls back to
					SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
			}
			if (frames_ <= 0)
				return;
			std::vector<double> callbackSamples;
			double* samples = nullptr;
			if (!(options_.fullPrecision && oracle::supported(options_.sampleType)))
			{
				if (outputSamples_.empty())
					callbackSamples.resize(static_cast<size_t>(frames_));
				samples = outputSamples_.empty() ? callbackSamples.data() : outputSamples_.data();
			}
			size_t inputSlot = 0;
			for (ASIOBufferInfo& info : infos_)
			{
				unsigned char* buffer = static_cast<unsigned char*>(info.buffers[index]);
				if (buffer == nullptr)
					continue;
				const size_t bytes = static_cast<size_t>(codec_.bytesPerSample) * static_cast<size_t>(frames_);
				if (info.isInput != ASIOFalse)
				{
					// Timing options keep the callback allocation-free; latency runs
					// observe the separate WASAPI capture instead of these records.
					if (options_.clickIntervalFrames == 0 && switchLog_.empty())
						inputRecords_[inputSlot].insert(inputRecords_[inputSlot].end(), buffer, buffer + bytes);
					inputSlot++;
				}
				else
				{
					if (options_.fullPrecision && oracle::supported(options_.sampleType))
					{
						for (long n = 0; n < frames_; n++)
							outputValues_[static_cast<size_t>(n)] = outputValue(info.channelNum,
								outputPosition_ + static_cast<uint64_t>(n));
						oracle::encode(options_.sampleType, outputValues_.data(), buffer, static_cast<size_t>(frames_));
					}
					else
					{
						for (long n = 0; n < frames_; n++)
							samples[static_cast<size_t>(n)] = static_cast<double>(
								outputSample(info.channelNum, outputPosition_ + static_cast<uint64_t>(n)));
						codec_.fromDouble(samples, buffer, static_cast<unsigned>(frames_));
					}
				}
			}
			outputPosition_ += static_cast<uint64_t>(frames_);
			if (onSwitch != nullptr)
				onSwitch(*this, index);
			if (options_.callOutputReady && driver_ != nullptr)
				driver_->outputReady();
		}

		Options options_;
		ASIOCallbacks callbacks_ = {};
		ASIOTime lastTimeInfo_ = {};
		eapo::asio::SampleCodec codec_;
		IASIO* driver_ = nullptr;
		long frames_ = 0;
		std::vector<ASIOBufferInfo> infos_;
		std::vector<std::vector<unsigned char>> inputRecords_;
		std::vector<double> outputSamples_;
		std::vector<double> outputValues_;
		std::vector<SwitchLogEntry> switchLog_;
		size_t switchLogCount_ = 0;
		size_t switchLogOverflow_ = 0;
		int64_t qpcFrequency_ = 0;
		uint64_t outputPosition_ = 0;
		std::atomic<unsigned long> switches_{0};
		unsigned long timeInfoSwitches_ = 0;
		std::atomic<unsigned long> resetRequests_{0};
		std::atomic<unsigned long> latencyChanges_{0};
		unsigned long rateChanges_ = 0;
		double lastRateChange_ = 0.0;
	};

	inline HostStub* HostStub::current_ = nullptr;
}
