/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/AsioWrapper.h"
#include "asio/Clock.h"
#include "asio/DriverNameText.h"
#include "services/logging/Logging.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <new>

namespace eapo::asio
{
	namespace
	{
		std::atomic<long> instances{0};

		constexpr unsigned outputSlot = static_cast<unsigned>(Direction::Output);
		constexpr unsigned inputSlot = static_cast<unsigned>(Direction::Input);

		// Driver names are in the ANSI code page of this (the DAW's) process;
		// the WASAPI target narrowed its endpoint name with CP_ACP in this same
		// process, so CP_ACP widens it back exactly.
		void widen(const char* source, wchar_t* destination, size_t capacity) noexcept
		{
			drivername::widen(source, destination, capacity, CP_ACP);
		}

		template<typename Position>
		uint64_t joined(const Position& value) noexcept
		{
			return (static_cast<uint64_t>(value.hi) << 32) | value.lo;
		}

		template<typename Position>
		void split(uint64_t value, Position& result) noexcept
		{
			result.hi = static_cast<unsigned long>(value >> 32);
			result.lo = static_cast<unsigned long>(value & 0xffffffffu);
		}

		const char* const driverSuffix = " (EQ APO XT)";
	}

	AsioWrapper::AsioWrapper(IASIO* target, const GUID& wrapperClsid, const std::wstring& targetClsid,
		StreamOptions options, std::unique_ptr<IStreamProcessor> processor)
		: wrapperClsid_(wrapperClsid), targetClsid_(targetClsid),
		options_(std::move(options)), processor_(std::move(processor))
	{
		target->AddRef();
		*target_.put() = target;
		instances.fetch_add(1, std::memory_order_acq_rel);
	}

	AsioWrapper::~AsioWrapper()
	{
		// A host that releases the driver without disposing its buffers still
		// gets a clean teardown: stop the target and close the processor.
		if (state() == State::Running)
			stop();
		if (state() == State::Prepared)
			disposeBuffers();
		if (state() == State::Initialized)
			releaseQuarantine();
		target_.reset();
		instances.fetch_sub(1, std::memory_order_acq_rel);
	}

	long AsioWrapper::instanceCount() noexcept
	{
		return instances.load(std::memory_order_acquire);
	}

	// ---- IUnknown ----

	HRESULT STDMETHODCALLTYPE AsioWrapper::QueryInterface(REFIID riid, void** object)
	{
		if (object == nullptr)
			return E_POINTER;
		// ASIO hosts ask for the driver's own CLSID as the interface id.
		if (riid == IID_IUnknown || riid == wrapperClsid_)
		{
			*object = static_cast<IASIO*>(this);
			AddRef();
			return S_OK;
		}
		*object = nullptr;
		return E_NOINTERFACE;
	}

	// ---- control surface ----

	void AsioWrapper::setError(const char* message) noexcept
	{
		copyErrorMessage(errorMessage_, message);
	}

	ASIOBool AsioWrapper::init(void* sysHandle)
	{
		// Hosts init every listed driver to enumerate it, sometimes twice; a
		// second init on a live instance is a yes, not a restart. The
		// processor is never touched here (decision 6).
		if (state() != State::Loaded)
			return ASIOTrue;
		if (target_->init(sysHandle) == ASIOFalse)
		{
			char message[errorMessageBytes] = {};
			target_->getErrorMessage(message);
			setError(message);
			return ASIOFalse;
		}
		errorMessage_[0] = '\0';
		state_.store(State::Initialized, std::memory_order_release);
		return ASIOTrue;
	}

	void AsioWrapper::getDriverName(char* name)
	{
		char targetName[32] = {};
		target_->getDriverName(targetName);
		targetName[31] = '\0';
		const size_t suffixLength = std::strlen(driverSuffix);
		// Cut on a character boundary: half a double-byte character before
		// the suffix would garble the name in the DAW's list.
		const size_t baseLength = drivername::characterBoundary(
			targetName, std::strlen(targetName), 31 - suffixLength, CP_ACP);
		std::memcpy(name, targetName, baseLength);
		std::memcpy(name + baseLength, driverSuffix, suffixLength);
		name[baseLength + suffixLength] = '\0';
	}

	long AsioWrapper::getDriverVersion()
	{
		return target_->getDriverVersion();
	}

	void AsioWrapper::getErrorMessage(char* string)
	{
		if (errorMessage_[0] != '\0')
		{
			std::memcpy(string, errorMessage_, sizeof(errorMessage_));
			return;
		}
		target_->getErrorMessage(string);
	}

	ASIOError AsioWrapper::getChannels(long* numInputChannels, long* numOutputChannels)
	{
		return target_->getChannels(numInputChannels, numOutputChannels);
	}

	ASIOError AsioWrapper::getLatencies(long* inputLatency, long* outputLatency)
	{
		const ASIOError error = target_->getLatencies(inputLatency, outputLatency);
		if (error != ASE_OK || state() < State::Prepared)
			return error;
		if (inputLatency != nullptr && processorEnabled(Direction::Input))
			*inputLatency += static_cast<long>(extraLatencyFrames_);
		if (outputLatency != nullptr && processorEnabled(Direction::Output))
			*outputLatency += static_cast<long>(extraLatencyFrames_);
		if (bridge_ != nullptr)
		{
			if (inputLatency != nullptr)
				*inputLatency = static_cast<long>(std::ceil(*inputLatency * applicationRate_ / format_.sampleRate)) + static_cast<long>(bridge_->inputLatencyFrames());
			if (outputLatency != nullptr)
				*outputLatency = static_cast<long>(std::ceil(*outputLatency * applicationRate_ / format_.sampleRate)) + static_cast<long>(bridge_->outputLatencyFrames());
		}
		return error;
	}

	ASIOError AsioWrapper::getBufferSize(long* minSize, long* maxSize, long* preferredSize, long* granularity)
	{
		return target_->getBufferSize(minSize, maxSize, preferredSize, granularity);
	}

	ASIOError AsioWrapper::canSampleRate(ASIOSampleRate sampleRate)
	{
		ASIOSampleRate deviceRate = 0.0;
		if (resamplingDeviceRate(deviceRate))
			return sampleRate == deviceRate
				|| (RateConverter::supports(sampleRate, deviceRate) && RateConverter::supports(deviceRate, sampleRate))
				? ASE_OK : ASE_NoClock;
		return target_->canSampleRate(sampleRate);
	}

	ASIOError AsioWrapper::getSampleRate(ASIOSampleRate* sampleRate)
	{
		ASIOSampleRate deviceRate = 0.0;
		if (resamplingDeviceRate(deviceRate))
		{
			if (sampleRate == nullptr)
				return ASE_InvalidParameter;
			*sampleRate = state() >= State::Prepared ? applicationRate_ : (chosenRate_ != 0.0 ? chosenRate_ : deviceRate);
			return ASE_OK;
		}
		return target_->getSampleRate(sampleRate);
	}

	ASIOError AsioWrapper::setSampleRate(ASIOSampleRate sampleRate)
	{
		// The target answers with sampleRateDidChange, which is where a live
		// stream is marked stale and the DAW is asked to reset.
		// With resampling allowed, the application changes independently, so
		// its notification and reset originate here instead.
		ASIOSampleRate deviceRate = 0.0;
		if (resamplingDeviceRate(deviceRate))
		{
			if (sampleRate != deviceRate
				&& !(RateConverter::supports(sampleRate, deviceRate) && RateConverter::supports(deviceRate, sampleRate)))
				return ASE_NoClock;
			const bool changed = (chosenRate_ != 0.0 ? chosenRate_ : applicationRate_) != sampleRate;
			chosenRate_ = sampleRate;
			if (changed && state() >= State::Prepared)
			{
				formatStale_.store(true, std::memory_order_release);
				if (host_.present && host_.calls.sampleRateDidChange != nullptr)
					host_.calls.sampleRateDidChange(sampleRate);
				if (host_.present && host_.supportsResetRequest)
					host_.calls.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
			}
			return ASE_OK;
		}
		return target_->setSampleRate(sampleRate);
	}

	ASIOError AsioWrapper::getClockSources(ASIOClockSource* clocks, long* numSources)
	{
		return target_->getClockSources(clocks, numSources);
	}

	ASIOError AsioWrapper::setClockSource(long reference)
	{
		return target_->setClockSource(reference);
	}

	ASIOError AsioWrapper::getSamplePosition(ASIOSamples* sPos, ASIOTimeStamp* tStamp)
	{
		if (bridge_ == nullptr)
			return target_->getSamplePosition(sPos, tStamp);
		if (sPos == nullptr || tStamp == nullptr)
			return ASE_InvalidParameter;
		ASIOSamples devicePosition = {};
		ASIOTimeStamp deviceTime = {};
		const ASIOError error = target_->getSamplePosition(&devicePosition, &deviceTime);
		if (error != ASE_OK)
			return error;
		AsioTimeInfo mapped = {};
		applicationTime(mapped, devicePosition, deviceTime);
		*sPos = mapped.samplePosition;
		*tStamp = mapped.systemTime;
		return ASE_OK;
	}

	ASIOError AsioWrapper::getChannelInfo(ASIOChannelInfo* info)
	{
		const ASIOError error = target_->getChannelInfo(info);
		if (error == ASE_OK && info != nullptr && options_.float64Samples)
		{
			SampleCodec targetCodec;
			if (findSampleCodec(info->type, targetCodec))
				info->type = ASIOSTFloat64LSB;
		}
		return error;
	}

	ASIOError AsioWrapper::controlPanel()
	{
		return target_->controlPanel();
	}

	ASIOError AsioWrapper::future(long selector, void* opt)
	{
		return target_->future(selector, opt);
	}

	bool AsioWrapper::resamplingDeviceRate(ASIOSampleRate& rate)
	{
		if (!options_.allowResampling)
			return false;
		if (target_->getSampleRate(&rate) == ASE_OK && rate > 0.0)
			return true;
		if (!rateUnavailableLogged_)
		{
			rateUnavailableLogged_ = true;
			LogFStatic(L"ASIO wrapper: the target did not report a sample rate; following the application's rate");
		}
		return false;
	}

	long AsioWrapper::deviceBufferSize(long applicationFrames, double deviceRate)
	{
		long minimum = 0, maximum = 0, preferred = 0, granularity = 0;
		if (target_->getBufferSize(&minimum, &maximum, &preferred, &granularity) != ASE_OK
			|| minimum <= 0 || maximum < minimum)
			return applicationFrames;
		if (granularity == 0)
			return preferred > 0 ? preferred : applicationFrames;
		const double wanted = applicationFrames * deviceRate / applicationRate_;
		long selected = minimum;
		double best = (std::numeric_limits<double>::infinity)();
		auto consider = [&](int64_t candidate) {
			if (candidate < minimum || candidate > maximum)
				return;
			// exp(abs(log(candidate / wanted))) has the same ordering,
			// without unequal log rounding at an exact geometric tie.
			const double distance = candidate < wanted ? wanted / static_cast<double>(candidate) : static_cast<double>(candidate) / wanted;
			if (distance < best || (distance == best && candidate < selected))
			{
				best = distance;
				selected = static_cast<long>(candidate);
			}
		};
		if (granularity == -1)
		{
			for (int64_t candidate = 1; candidate <= maximum; candidate *= 2)
				consider(candidate);
		}
		else if (granularity > 0)
		{
			const int64_t steps = static_cast<int64_t>(std::floor((wanted - minimum) / granularity));
			const int64_t last = (static_cast<int64_t>(maximum) - minimum) / granularity;
			const int64_t lower = (std::clamp)(steps, int64_t(0), last);
			consider(minimum + lower * granularity);
			consider(minimum + (lower + 1) * granularity);
		}
		return selected;
	}

	void AsioWrapper::Planes::prepare(long channels, long frames)
	{
		storage.assign(static_cast<size_t>(channels) * static_cast<size_t>(frames), 0.0);
		pointers.resize(static_cast<size_t>(channels));
		for (size_t channel = 0; channel < pointers.size(); channel++)
			pointers[channel] = storage.data() + channel * static_cast<size_t>(frames);
	}

	void AsioWrapper::prepareBridge()
	{
		std::vector<bool> inputs(static_cast<size_t>(inputCount_));
		std::vector<bool> outputs(static_cast<size_t>(outputCount_));
		for (const Channel& channel : channels_)
		{
			std::vector<bool>& open = channel.input ? inputs : outputs;
			open[static_cast<size_t>(channel.index)] = channel.hostBuffers[0] != nullptr;
		}
		for (unsigned slot = 0; slot < directionCount; slot++)
		{
			const long count = slot == inputSlot ? inputCount_ : outputCount_;
			applicationPlanes_[slot].prepare(count, applicationFrames_);
			devicePlanes_[slot].prepare(count, deviceFrames_);
		}
		auto prepared = std::make_unique<RateBridge>();
		prepared->prepare(applicationRate_, format_.sampleRate, static_cast<uint32_t>(applicationFrames_),
			static_cast<uint32_t>(deviceFrames_), inputs, outputs);
		bridge_ = std::move(prepared);
	}

	void AsioWrapper::applicationTime(AsioTimeInfo& result, const ASIOSamples& position, const ASIOTimeStamp& stamp) const noexcept
	{
		const uint64_t applicationPosition = applicationCalls_.load(std::memory_order_acquire) * static_cast<uint64_t>(applicationFrames_);
		split(applicationPosition, result.samplePosition);
		// Before this run's origin is known (no device period yet, or no valid
		// clock so far), the device's current position stands in for it.
		const uint64_t origin = deviceOriginKnown_.load(std::memory_order_acquire)
			? deviceOrigin_.load(std::memory_order_relaxed) : joined(position);
		const double nanos = static_cast<double>(joined(stamp))
			+ (static_cast<double>(applicationPosition) * format_.sampleRate / applicationRate_
				+ static_cast<double>(origin) - static_cast<double>(joined(position))) * 1.0e9 / format_.sampleRate;
		// A device may latch a near-zero stamp slightly after its position.
		// ASIOTimeStamp is unsigned; do not wrap a negative extrapolation.
		split(static_cast<uint64_t>((std::max)(0.0, nanos)), result.systemTime);
		result.sampleRate = applicationRate_;
		result.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid;
	}

	double** AsioWrapper::processBridge(Direction direction, bool silent) noexcept
	{
		const unsigned slot = slotOf(direction);
		double** original = devicePlanes_[slot].pointers.data();
		if (!processorEnabled(direction) || processorGone_.load(std::memory_order_acquire))
			return original;
		if (silent)
		{
			stats_.staleBlocks++;
			return original;
		}
		double** planes = processor_->planes(direction);
		if (planes == nullptr)
			return original;
		for (size_t channel = 0; channel < devicePlanes_[slot].pointers.size(); channel++)
			std::copy_n(original[channel], deviceFrames_, planes[channel]);
		const uint64_t started = static_cast<uint64_t>(Clock::ticks());
		const Outcome outcome = processor_->process(direction);
		account(direction, outcome, started);
		return planesCarryAudio(outcome) ? planes : original;
	}

	void AsioWrapper::switchBridge(long index, ASIOBool direct, const ASIOTime* time) noexcept
	{
		const bool silent = formatStale_.load(std::memory_order_acquire);
		for (const Channel& channel : channels_)
		{
			if (channel.input)
			{
				double* const plane = devicePlanes_[inputSlot].pointers[static_cast<size_t>(channel.index)];
				if (silent)
					std::fill_n(plane, deviceFrames_, 0.0);
				else
					channel.targetCodec.toDouble(channel.targetBuffers[index], plane, static_cast<unsigned>(deviceFrames_));
			}
		}
		bridge_->pushDeviceInput(processBridge(Direction::Input, silent));
		ASIOSamples devicePosition = {};
		ASIOTimeStamp deviceTime = {};
		bool clockValid = false;
		if (time != nullptr && (time->timeInfo.flags & (kSystemTimeValid | kSamplePositionValid)) == (kSystemTimeValid | kSamplePositionValid))
		{
			devicePosition = time->timeInfo.samplePosition;
			deviceTime = time->timeInfo.systemTime;
			clockValid = true;
		}
		else
			clockValid = target_->getSamplePosition(&devicePosition, &deviceTime) == ASE_OK;
		if (clockValid && !deviceOriginKnown_.load(std::memory_order_relaxed))
		{
			deviceOrigin_.store(joined(devicePosition) - devicePeriods_ * static_cast<uint64_t>(deviceFrames_), std::memory_order_relaxed);
			deviceOriginKnown_.store(true, std::memory_order_release);
		}
		for (uint32_t call = 0; call < bridge_->maxCallsPerPeriod() && bridge_->applicationDue(); call++)
		{
			bridge_->popApplicationInput(applicationPlanes_[inputSlot].pointers.data());
			if (silent)
			{
				// Do not hand old-rate input to the application while it resets.
				std::fill(applicationPlanes_[inputSlot].storage.begin(), applicationPlanes_[inputSlot].storage.end(), 0.0);
			}
			for (const Channel& channel : channels_)
			{
				if (channel.input && channel.hostBuffers[applicationIndex_] != nullptr)
					channel.hostCodec.fromDouble(applicationPlanes_[inputSlot].pointers[static_cast<size_t>(channel.index)], channel.hostBuffers[applicationIndex_], static_cast<unsigned>(applicationFrames_));
			}
			if (host_.supportsTimeInfo)
			{
				ASIOTime local = {};
				applicationTime(local.timeInfo, devicePosition, deviceTime);
				if (!clockValid)
					local.timeInfo.flags &= ~kSystemTimeValid;
				host_.calls.bufferSwitchTimeInfo(&local, applicationIndex_, direct);
			}
			else if (host_.calls.bufferSwitch != nullptr)
				host_.calls.bufferSwitch(applicationIndex_, direct);
			applicationCalls_.fetch_add(1, std::memory_order_release);
			// Output is taken when bufferSwitch returns, even with outputReady.
			// A host filling later on another thread is one buffer late, as it
			// is on the unconverted path without outputReady.
			for (const Channel& channel : channels_)
			{
				if (!channel.input)
				{
					double* const plane = applicationPlanes_[outputSlot].pointers[static_cast<size_t>(channel.index)];
					if (channel.hostBuffers[applicationIndex_] != nullptr)
						channel.hostCodec.toDouble(channel.hostBuffers[applicationIndex_], plane, static_cast<unsigned>(applicationFrames_));
					else
						std::fill_n(plane, applicationFrames_, 0.0);
				}
			}
			if (silent)
			{
				// Keep the callback cadence, but discard output made for the stale format.
				std::fill(applicationPlanes_[outputSlot].storage.begin(), applicationPlanes_[outputSlot].storage.end(), 0.0);
			}
			bridge_->pushApplicationOutput(applicationPlanes_[outputSlot].pointers.data());
			applicationIndex_ ^= 1;
		}
		bridge_->popDeviceOutput(devicePlanes_[outputSlot].pointers.data());
		if (silent)
		{
			// Converter history can still contain audio from before the rate change.
			std::fill(devicePlanes_[outputSlot].storage.begin(), devicePlanes_[outputSlot].storage.end(), 0.0);
		}
		double** output = processBridge(Direction::Output, silent);
		for (const Channel& channel : channels_)
		{
			if (!channel.input)
				channel.targetCodec.fromDouble(output[static_cast<size_t>(channel.index)], channel.targetBuffers[index], static_cast<unsigned>(deviceFrames_));
		}
		if (hostUsesOutputReady_.load(std::memory_order_acquire) && targetOutputReady_ == ASE_OK)
			target_->outputReady();
		devicePeriods_++;
	}

	// ---- buffers ----

	ASIOError AsioWrapper::prepareChannels(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize)
	{
		long inputs = 0, outputs = 0;
		ASIOError error = target_->getChannels(&inputs, &outputs);
		if (error != ASE_OK)
			return error;
		if (inputs < 0 || outputs < 0 || inputs + outputs == 0)
		{
			setError("The wrapped driver reports no channels");
			return ASE_NotPresent;
		}

		inputCount_ = inputs;
		outputCount_ = outputs;
		try
		{
			channels_.assign(static_cast<size_t>(inputs + outputs), Channel());
			targetInfos_.assign(channels_.size(), ASIOBufferInfo());
			for (unsigned slot = 0; slot < directionCount; slot++)
				conversion_[slot].resize(static_cast<size_t>((std::max)(bufferSize, deviceFrames_)));
		}
		catch (const std::bad_alloc&)
		{
			releaseChannels();
			return ASE_NoMemory;
		}

		for (size_t i = 0; i < channels_.size(); i++)
		{
			Channel& channel = channels_[i];
			channel.input = i < static_cast<size_t>(inputs);
			channel.index = channel.input ? static_cast<long>(i) : static_cast<long>(i) - inputs;

			ASIOChannelInfo info = {};
			info.channel = channel.index;
			info.isInput = channel.input ? ASIOTrue : ASIOFalse;
			error = target_->getChannelInfo(&info);
			if (error != ASE_OK)
			{
				releaseChannels();
				return error;
			}
			if (!findSampleCodec(info.type, channel.targetCodec))
			{
				releaseChannels();
				setError("The wrapped driver uses a sample format EQ APO XT cannot process (DSD?)");
				return ASE_InvalidMode;
			}
			channel.hostCodec = channel.targetCodec;
			if (options_.float64Samples)
				findSampleCodec(ASIOSTFloat64LSB, channel.hostCodec);

			targetInfos_[i].isInput = info.isInput;
			targetInfos_[i].channelNum = channel.index;
			targetInfos_[i].buffers[0] = nullptr;
			targetInfos_[i].buffers[1] = nullptr;
		}

		for (long i = 0; i < numChannels; i++)
		{
			ASIOBufferInfo& info = bufferInfos[i];
			const bool input = info.isInput != ASIOFalse;
			const long count = input ? inputs : outputs;
			if (info.channelNum < 0 || info.channelNum >= count)
			{
				releaseChannels();
				return ASE_InvalidParameter;
			}
			Channel& channel = channels_[static_cast<size_t>(input ? info.channelNum : inputs + info.channelNum)];
			if (channel.hostInfo != nullptr)
			{
				releaseChannels();
				return ASE_InvalidParameter;
			}
			channel.hostInfo = &info;
			const size_t bytes = static_cast<size_t>(channel.hostCodec.bytesPerSample) * static_cast<size_t>(bufferSize);
			for (int half = 0; half < 2; half++)
			{
				channel.hostBuffers[half] = new(std::nothrow) unsigned char[bytes];
				if (channel.hostBuffers[half] == nullptr)
				{
					releaseChannels();
					return ASE_NoMemory;
				}
				std::memset(channel.hostBuffers[half], 0, bytes);
			}
		}
		return ASE_OK;
	}

	bool AsioWrapper::retireCallbacks(const char* during) noexcept
	{
		ASIOCallbacks* retired = trampolines_;
		CallbackTrampolines::release(this);
		bool drained = CallbackTrampolines::drained(retired);
		for (int i = 0; i < 2000 && !drained; i++)
		{
			Sleep(1);
			drained = CallbackTrampolines::drained(retired);
		}
		trampolines_ = nullptr;
		if (!drained)
		{
			// Keep both the buffers and the host callback snapshot immutable
			// until the quarantined callback leaves. createBuffers refuses to
			// publish another snapshot while this pointer is live.
			quarantinedCallbacks_ = retired;
			LogFStatic(L"ASIO wrapper: a callback from the driver was still running 2 s after %S; its buffers are kept, not freed", during);
		}
		return drained;
	}

	bool AsioWrapper::releaseQuarantine() noexcept
	{
		if (quarantinedCallbacks_ == nullptr)
			return true;
		if (!CallbackTrampolines::drained(quarantinedCallbacks_))
			return false;
		quarantinedCallbacks_ = nullptr;
		finishBufferCleanup(quarantineDisposesTarget_, quarantineClosesProcessor_);
		quarantineDisposesTarget_ = false;
		quarantineClosesProcessor_ = false;
		return true;
	}

	void AsioWrapper::releaseChannels() noexcept
	{
		for (Channel& channel : channels_)
		{
			for (int half = 0; half < 2; half++)
			{
				delete[] static_cast<unsigned char*>(channel.hostBuffers[half]);
				channel.hostBuffers[half] = nullptr;
			}
			if (channel.hostInfo != nullptr)
			{
				channel.hostInfo->buffers[0] = nullptr;
				channel.hostInfo->buffers[1] = nullptr;
			}
		}
		bridge_.reset();
		for (unsigned slot = 0; slot < directionCount; slot++)
		{
			applicationPlanes_[slot] = Planes();
			devicePlanes_[slot] = Planes();
		}
		channels_.clear();
		targetInfos_.clear();
		for (unsigned slot = 0; slot < directionCount; slot++)
			std::vector<double>().swap(conversion_[slot]);
		inputCount_ = 0;
		outputCount_ = 0;
	}

	void AsioWrapper::detachHostBufferInfos() noexcept
	{
		for (Channel& channel : channels_)
		{
			if (channel.hostInfo != nullptr)
			{
				channel.hostInfo->buffers[0] = nullptr;
				channel.hostInfo->buffers[1] = nullptr;
				channel.hostInfo = nullptr;
			}
		}
	}

	ASIOError AsioWrapper::finishBufferCleanup(bool disposeTarget, bool closeProcessor) noexcept
	{
		const ASIOError error = disposeTarget ? target_->disposeBuffers() : ASE_OK;
		if (closeProcessor)
			processor_->close();
		releaseChannels();
		host_.clear();
		return error;
	}

	void AsioWrapper::deferBufferCleanup(bool disposeTarget, bool closeProcessor) noexcept
	{
		// The caller still owns its ASIOBufferInfo array. Return its pointers now
		// and retain only wrapper-owned storage while the callback drains.
		detachHostBufferInfos();
		quarantineDisposesTarget_ = disposeTarget;
		quarantineClosesProcessor_ = closeProcessor;
	}

	bool AsioWrapper::fillFormat(long bufferSize)
	{
		format_ = StreamFormat();
		ASIOSampleRate rate = 0.0;
		if (target_->getSampleRate(&rate) != ASE_OK || !(rate > 0.0))
		{
			setError("The wrapped driver did not report a sample rate");
			return false;
		}
		format_.sampleRate = rate;
		format_.frames = static_cast<uint32_t>(bufferSize);
		format_.channels[outputSlot] = options_.processOutput ? static_cast<uint32_t>(outputCount_) : 0;
		format_.channels[inputSlot] = options_.processInput ? static_cast<uint32_t>(inputCount_) : 0;
		format_.mode = options_.mode;
		format_.deadlineUs = syncDeadlineUs(format_, options_);

		char targetName[32] = {};
		target_->getDriverName(targetName);
		targetName[31] = '\0';
		widen(targetName, format_.deviceName, sizeof(format_.deviceName) / sizeof(wchar_t));

		const size_t guidCapacity = sizeof(format_.deviceGuid) / sizeof(wchar_t);
		size_t i = 0;
		for (; i + 1 < guidCapacity && i < targetClsid_.size(); i++)
			format_.deviceGuid[i] = targetClsid_[i];
		format_.deviceGuid[i] = L'\0';
		return true;
	}

	ASIOError AsioWrapper::createBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks)
	{
		if (state() != State::Initialized)
			return ASE_InvalidMode;
		if (bufferInfos == nullptr || numChannels <= 0 || bufferSize <= 0 || callbacks == nullptr)
			return ASE_InvalidParameter;
		if (!releaseQuarantine())
		{
			setError("The wrapped driver still has a callback from the previous stream running");
			return ASE_InvalidMode;
		}

		applicationFrames_ = bufferSize;
		deviceFrames_ = bufferSize;
		ASIOSampleRate deviceRate = 0.0;
		const bool resampling = resamplingDeviceRate(deviceRate);
		streamResampling_.store(resampling, std::memory_order_release);
		if (resampling)
		{
			applicationRate_ = chosenRate_ != 0.0 ? chosenRate_ : deviceRate;
			if (applicationRate_ != deviceRate)
			{
				if (!(RateConverter::supports(applicationRate_, deviceRate) && RateConverter::supports(deviceRate, applicationRate_)))
					return ASE_NoClock;
				deviceFrames_ = deviceBufferSize(bufferSize, deviceRate);
			}
		}
		host_.set(*callbacks);

		ASIOError error = prepareChannels(bufferInfos, numChannels, bufferSize);
		if (error != ASE_OK)
			return error;

		trampolines_ = CallbackTrampolines::claim(this);
		if (trampolines_ == nullptr)
		{
			releaseChannels();
			setError("EQ APO XT: no free callback slot in this process");
			return ASE_NoMemory;
		}

		error = target_->createBuffers(targetInfos_.data(), static_cast<long>(targetInfos_.size()), deviceFrames_, trampolines_);
		if (error != ASE_OK)
		{
			if (retireCallbacks("a failed target createBuffers"))
			{
				releaseChannels();
				host_.clear();
			}
			else
			{
				deferBufferCleanup(false, false);
			}
			return error;
		}

		for (size_t i = 0; i < channels_.size(); i++)
		{
			channels_[i].targetBuffers[0] = targetInfos_[i].buffers[0];
			channels_[i].targetBuffers[1] = targetInfos_[i].buffers[1];
			if (channels_[i].hostInfo != nullptr)
			{
				channels_[i].hostInfo->buffers[0] = channels_[i].hostBuffers[0];
				channels_[i].hostInfo->buffers[1] = channels_[i].hostBuffers[1];
			}
		}

		auto unwind = [this](bool closeProcessor) noexcept {
			if (retireCallbacks("a failed createBuffers"))
				finishBufferCleanup(true, closeProcessor);
			else
				deferBufferCleanup(true, closeProcessor);
		};

		if (!fillFormat(deviceFrames_))
		{
			unwind(false);
			return ASE_HWMalfunction;
		}

		if (!resampling)
			applicationRate_ = format_.sampleRate;
		try
		{
			if (applicationRate_ != format_.sampleRate)
				prepareBridge();
		}
		catch (const std::exception&)
		{
			unwind(false);
			setError("Could not prepare the sample rate bridge");
			return ASE_NoMemory;
		}

		OpenReport report;
		try
		{
			report = processor_->open(format_, options_);
		}
		catch (const std::exception& e)
		{
			LogFStatic(L"ASIO wrapper: stream processor open threw a C++ exception: %S", e.what());
			report.status = OpenReport::Status::Unavailable;
			copyErrorMessage(report.message, "EQ APO XT engine host failed while opening the stream");
		}
		catch (...)
		{
			LogFStatic(L"ASIO wrapper: stream processor open threw an exception of unknown type");
			report.status = OpenReport::Status::Unavailable;
			copyErrorMessage(report.message, "EQ APO XT engine host failed while opening the stream");
		}
		if (report.status != OpenReport::Status::Ok)
		{
			unwind(true);
			setError(report.message[0] != '\0' ? report.message : "EQ APO XT engine host is not available");
			return report.status == OpenReport::Status::Rejected ? ASE_InvalidMode : ASE_HWMalfunction;
		}

		extraLatencyFrames_ = report.extraLatencyFrames;
		stats_ = StreamStats();
		targetOutputReady_ = bridge_ != nullptr ? target_->outputReady() : ASE_NotPresent;
		formatStale_.store(false, std::memory_order_release);
		staleDeviceRate_.store(0.0, std::memory_order_relaxed);
		processorGone_.store(false, std::memory_order_release);
		hostUsesOutputReady_.store(false, std::memory_order_release);
		pendingOutputIndex_.store(-1, std::memory_order_release);
		errorMessage_[0] = '\0';
		state_.store(State::Prepared, std::memory_order_release);
		return ASE_OK;
	}

	ASIOError AsioWrapper::disposeBuffers()
	{
		if (state() == State::Running)
			stop();
		if (state() != State::Prepared)
			return ASE_InvalidMode;
		const double staleRate = staleDeviceRate_.exchange(0.0, std::memory_order_relaxed);
		if (staleRate > 0.0)
			LogFStatic(L"ASIO wrapper: the device reported %.1f Hz while the entry was converting to %.1f Hz; it stayed silent until the application reopened it",
				staleRate, format_.sampleRate);

		// Refuse new switches first, then retire callbacks. The target and
		// processor buffers stay alive until a switch already inside leaves.
		state_.store(State::Initialized, std::memory_order_release);
		if (retireCallbacks("disposeBuffers"))
			return finishBufferCleanup(true, true);
		deferBufferCleanup(true, true);
		return ASE_OK;
	}

	ASIOError AsioWrapper::start()
	{
		if (state() != State::Prepared)
			return ASE_InvalidMode;
		if (processorGone_.load(std::memory_order_acquire))
		{
			setError("EQ APO XT engine host went away; reopen the device");
			return ASE_HWMalfunction;
		}
		pendingOutputIndex_.store(-1, std::memory_order_release);
		if (bridge_ != nullptr)
		{
			bridge_->reset();
			applicationIndex_ = 0;
			applicationCalls_.store(0, std::memory_order_release);
			deviceOriginKnown_.store(false, std::memory_order_release);
			devicePeriods_ = 0;
		}
		state_.store(State::Running, std::memory_order_release);
		const ASIOError error = target_->start();
		if (error != ASE_OK)
			state_.store(State::Prepared, std::memory_order_release);
		return error;
	}

	ASIOError AsioWrapper::stop()
	{
		if (state() != State::Running)
			return ASE_InvalidMode;
		const ASIOError error = target_->stop();
		state_.store(State::Prepared, std::memory_order_release);
		return error;
	}

	ASIOError AsioWrapper::outputReady()
	{
		hostUsesOutputReady_.store(true, std::memory_order_release);
		if (bridge_ != nullptr)
			return targetOutputReady_;
		const long index = pendingOutputIndex_.exchange(-1, std::memory_order_acq_rel);
		if (index >= 0 && state() == State::Running)
			commitOutput(index);
		return target_->outputReady();
	}

	// ---- the buffer switch ----

	bool AsioWrapper::processorEnabled(Direction direction) const noexcept
	{
		return format_.channelCount(direction) > 0;
	}

	bool AsioWrapper::planesCarryAudio(Outcome outcome) const noexcept
	{
		return outcome == Outcome::Processed || outcome == Outcome::LateHeld;
	}

	void AsioWrapper::onBufferSwitch(long doubleBufferIndex, ASIOBool directProcess) noexcept
	{
		switchBuffers(doubleBufferIndex, directProcess, nullptr);
	}

	ASIOTime* AsioWrapper::onBufferSwitchTimeInfo(ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess) noexcept
	{
		if (params != nullptr && (params->timeInfo.flags & kSampleRateValid) != 0)
			deviceRateReported(params->timeInfo.sampleRate);
		switchBuffers(doubleBufferIndex, directProcess, params);
		return params;
	}

	void AsioWrapper::switchBuffers(long index, ASIOBool direct, ASIOTime* time) noexcept
	{
		if (state() != State::Running || index < 0 || index > 1)
			return;

		if (bridge_ != nullptr)
		{
			switchBridge(index, direct, time);
			return;
		}
		runInput(index);

		pendingOutputIndex_.store(index, std::memory_order_release);
		if (host_.supportsTimeInfo)
		{
			ASIOTime local = {};
			ASIOTime* forwarded = time;
			if (forwarded == nullptr)
			{
				// The target used the old callback but the host wants time
				// info: hand it what the target can tell us.
				if (target_->getSamplePosition(&local.timeInfo.samplePosition, &local.timeInfo.systemTime) == ASE_OK)
					local.timeInfo.flags = kSystemTimeValid | kSamplePositionValid;
				local.timeInfo.sampleRate = format_.sampleRate;
				local.timeInfo.flags |= kSampleRateValid;
				forwarded = &local;
			}
			host_.calls.bufferSwitchTimeInfo(forwarded, index, direct);
		}
		else if (host_.calls.bufferSwitch != nullptr)
		{
			host_.calls.bufferSwitch(index, direct);
		}

		if (!hostUsesOutputReady_.load(std::memory_order_acquire))
		{
			const long pending = pendingOutputIndex_.exchange(-1, std::memory_order_acq_rel);
			if (pending == index)
				commitOutput(index);
		}
	}

	void AsioWrapper::account(Direction direction, Outcome outcome, uint64_t startTick) noexcept
	{
		const unsigned slot = slotOf(direction);
		const uint32_t elapsed = Clock::microseconds(static_cast<int64_t>(startTick), Clock::ticks());
		stats_.blocks[slot]++;
		stats_.lastProcessUs[slot] = elapsed;
		if (elapsed > stats_.maxProcessUs[slot])
			stats_.maxProcessUs[slot] = elapsed;
		if (outcome == Outcome::LateHeld || outcome == Outcome::LateDropped)
			stats_.late[slot]++;
		else if (outcome == Outcome::Gone)
		{
			stats_.gone[slot]++;
			processorGone_.store(true, std::memory_order_release);
		}
	}

	void AsioWrapper::copyOriginal(Direction direction, const SampleCodec& from, const void* source,
		const SampleCodec& to, void* destination) noexcept
	{
		if (from.type == to.type)
		{
			std::memcpy(destination, source,
				static_cast<size_t>(from.bytesPerSample) * static_cast<size_t>(deviceFrames_));
			return;
		}
		double* converted = conversion_[slotOf(direction)].data();
		from.toDouble(source, converted, static_cast<unsigned>(deviceFrames_));
		to.fromDouble(converted, destination, static_cast<unsigned>(deviceFrames_));
	}

	void AsioWrapper::runInput(long index) noexcept
	{
		if (inputCount_ == 0)
			return;
		const size_t first = 0;
		const size_t end = static_cast<size_t>(inputCount_);
		bool processed = false;
		const bool stale = formatStale_.load(std::memory_order_acquire);
		const bool silent = streamResampling_.load(std::memory_order_acquire) && stale;

		if (processorEnabled(Direction::Input) && !processorGone_.load(std::memory_order_acquire))
		{
			if (stale)
			{
				stats_.staleBlocks++;
			}
			else
			{
				double** planes = processor_->planes(Direction::Input);
				if (planes != nullptr)
				{
					for (size_t i = first; i < end; i++)
						channels_[i].targetCodec.toDouble(channels_[i].targetBuffers[index], planes[i], static_cast<unsigned>(deviceFrames_));
					const uint64_t started = static_cast<uint64_t>(Clock::ticks());
					const Outcome outcome = processor_->process(Direction::Input);
					account(Direction::Input, outcome, started);
					if (planesCarryAudio(outcome))
					{
						for (size_t i = first; i < end; i++)
						{
							if (channels_[i].hostBuffers[index] != nullptr)
								channels_[i].hostCodec.fromDouble(planes[i], channels_[i].hostBuffers[index], static_cast<unsigned>(deviceFrames_));
						}
						processed = true;
					}
				}
			}
		}

		// processed is set inside the branch above; cppcheck 2.22 follows only
		// its initial value.
		// cppcheck-suppress knownConditionTrueFalse
		if (!processed)
		{
			for (size_t i = first; i < end; i++)
			{
				if (channels_[i].hostBuffers[index] != nullptr)
				{
					if (silent)
					{
						const size_t bytes = static_cast<size_t>(channels_[i].hostCodec.bytesPerSample) * static_cast<size_t>(deviceFrames_);
						std::memset(channels_[i].hostBuffers[index], 0, bytes);
					}
					else
					{
						copyOriginal(Direction::Input, channels_[i].targetCodec, channels_[i].targetBuffers[index],
							channels_[i].hostCodec, channels_[i].hostBuffers[index]);
					}
				}
			}
		}
	}

	void AsioWrapper::commitOutput(long index) noexcept
	{
		if (outputCount_ == 0)
			return;
		const size_t first = static_cast<size_t>(inputCount_);
		const size_t end = channels_.size();
		bool processed = false;
		const bool stale = formatStale_.load(std::memory_order_acquire);
		const bool silent = streamResampling_.load(std::memory_order_acquire) && stale;

		if (processorEnabled(Direction::Output) && !processorGone_.load(std::memory_order_acquire))
		{
			if (stale)
			{
				stats_.staleBlocks++;
			}
			else
			{
				double** planes = processor_->planes(Direction::Output);
				if (planes != nullptr)
				{
					for (size_t i = first; i < end; i++)
					{
						double* plane = planes[i - first];
						if (channels_[i].hostBuffers[index] != nullptr)
							channels_[i].hostCodec.toDouble(channels_[i].hostBuffers[index], plane, static_cast<unsigned>(deviceFrames_));
						else
							std::memset(plane, 0, sizeof(double) * static_cast<size_t>(deviceFrames_));
					}
					const uint64_t started = static_cast<uint64_t>(Clock::ticks());
					const Outcome outcome = processor_->process(Direction::Output);
					account(Direction::Output, outcome, started);
					if (planesCarryAudio(outcome))
					{
						for (size_t i = first; i < end; i++)
							channels_[i].targetCodec.fromDouble(planes[i - first], channels_[i].targetBuffers[index], static_cast<unsigned>(deviceFrames_));
						processed = true;
					}
				}
			}
		}

		// processed is set inside the branch above; cppcheck 2.22 follows only
		// its initial value.
		// cppcheck-suppress knownConditionTrueFalse
		if (!processed)
		{
			for (size_t i = first; i < end; i++)
			{
				const size_t bytes = static_cast<size_t>(channels_[i].targetCodec.bytesPerSample) * static_cast<size_t>(deviceFrames_);
				if (silent)
					std::memset(channels_[i].targetBuffers[index], 0, bytes);
				else if (channels_[i].hostBuffers[index] != nullptr)
				{
					copyOriginal(Direction::Output, channels_[i].hostCodec, channels_[i].hostBuffers[index],
						channels_[i].targetCodec, channels_[i].targetBuffers[index]);
				}
				else
					std::memset(channels_[i].targetBuffers[index], 0, bytes);
			}
		}
	}

	// ---- target notifications ----

	void AsioWrapper::deviceRateReported(ASIOSampleRate rate) noexcept
	{
		if (!streamResampling_.load(std::memory_order_acquire) || state() < State::Prepared || !(rate > 0.0))
			return;
		// External clocks report measured rates such as 47999.8, while the
		// closest standard rates are 8.8 percent apart.
		if (std::abs(rate - format_.sampleRate) <= 0.02 * format_.sampleRate)
			return;
		const bool wasStale = formatStale_.exchange(true, std::memory_order_acq_rel);
		if (wasStale)
			return;
		// This can run on the device's callback thread, so the log line waits
		// for disposeBuffers.
		staleDeviceRate_.store(rate, std::memory_order_relaxed);
		if (host_.present && host_.supportsResetRequest)
			host_.calls.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
	}

	void AsioWrapper::onSampleRateDidChange(ASIOSampleRate rate) noexcept
	{
		if (streamResampling_.load(std::memory_order_acquire))
		{
			deviceRateReported(rate);
			return;
		}
		bool askForReset = false;
		if (state() >= State::Prepared && rate != format_.sampleRate)
		{
			// The engines were built for the old rate. Filtering at the wrong
			// rate is worse than no filtering, so pass through until the DAW
			// reopens the device, and ask it to.
			formatStale_.store(true, std::memory_order_release);
			askForReset = true;
		}
		if (host_.present && host_.calls.sampleRateDidChange != nullptr)
			host_.calls.sampleRateDidChange(rate);
		if (askForReset && host_.present && host_.supportsResetRequest)
			host_.calls.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
	}

	long AsioWrapper::onAsioMessage(long selector, long value, void* message, double* opt) noexcept
	{
		switch (selector)
		{
		case kAsioSelectorSupported:
			if (value == kAsioSupportsTimeInfo)
				return host_.supportsTimeInfo ? 1 : 0;
			break;
		case kAsioSupportsTimeInfo:
			// Answered from what the DAW told us at createBuffers, which is
			// why the DAW is asked before the target's createBuffers runs.
			return host_.supportsTimeInfo ? 1 : 0;
		case kAsioEngineVersion:
			if (!host_.present || host_.calls.asioMessage == nullptr)
				return 2;
			break;
		default:
			break;
		}
		if (host_.present && host_.calls.asioMessage != nullptr)
			return host_.calls.asioMessage(selector, value, message, opt);
		return 0;
	}
}
