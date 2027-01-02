/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/AsioWrapper.h"
#include "asio/EntryOptions.h"
#include "asio/LoopbackChannels.h"
#include "asio/PreferredBuffer.h"
#include "asio/RatePlan.h"
#include "asio/Clock.h"
#include "asio/DriverNameText.h"
#include "services/logging/Logging.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iterator>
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

		// The ASIO result codes by name, for the log lines below.
		const char* resultName(ASIOError error) noexcept
		{
			switch (error)
			{
			case ASE_OK: return "ASE_OK";
			case ASE_SUCCESS: return "ASE_SUCCESS";
			case ASE_NotPresent: return "ASE_NotPresent";
			case ASE_HWMalfunction: return "ASE_HWMalfunction";
			case ASE_InvalidParameter: return "ASE_InvalidParameter";
			case ASE_InvalidMode: return "ASE_InvalidMode";
			case ASE_SPNotAdvancing: return "ASE_SPNotAdvancing";
			case ASE_NoClock: return "ASE_NoClock";
			case ASE_NoMemory: return "ASE_NoMemory";
			default: return "an unknown result";
			}
		}

		// A configuration's delay is the sum of what its filters report, a
		// plug-in's own figure among them, so it is added without overflowing.
		long plusFrames(long latency, uint32_t frames) noexcept
		{
			const long long sum = static_cast<long long>(latency) + static_cast<long long>(frames);
			const long long most = (std::numeric_limits<long>::max)();
			return static_cast<long>(sum > most ? most : sum);
		}
	}

	AsioWrapper::AsioWrapper(IASIO* target, const GUID& wrapperClsid, const std::wstring& targetClsid,
		StreamOptions options, std::unique_ptr<IStreamProcessor> processor, drivername::IAsciiDriverName* asciiName,
		ApplicationRates* rates)
		: asciiName_(asciiName), rates_(rates), wrapperClsid_(wrapperClsid), targetClsid_(targetClsid),
		options_(std::move(options)), processor_(std::move(processor))
	{
		options_.loopbackChannels = (std::min)(options_.loopbackChannels, LoopbackChannels::maxLoopbackChannels);
		target->AddRef();
		*target_.put() = target;
		instances.fetch_add(1, std::memory_order_acq_rel);
	}

	AsioWrapper::~AsioWrapper()
	{
		LogF(L"ASIO wrapper: the application released the driver");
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

	bool AsioWrapper::answerIsNew(Call call, std::initializer_list<int64_t> answer) noexcept
	{
		if (state() == State::Running)
			return false;
		uint64_t key = 1469598103934665603ull ^ static_cast<uint64_t>(call);
		for (const int64_t part : answer)
		{
			key ^= static_cast<uint64_t>(part);
			key *= 1099511628211ull;
		}
		const size_t kind = static_cast<size_t>(call);
		std::lock_guard<std::mutex> lock(answersMutex_);
		size_t& count = loggedAnswerCount_[kind];
		if (count == answersPerCall)
			return false;
		for (size_t i = 0; i < count; ++i)
			if (loggedAnswers_[kind][i] == key)
				return false;
		loggedAnswers_[kind][count++] = key;
		return true;
	}

	void AsioWrapper::forgetAnswers(Call call) noexcept
	{
		std::lock_guard<std::mutex> lock(answersMutex_);
		loggedAnswerCount_[static_cast<size_t>(call)] = 0;
	}

	// An application that chose a rate and was asked to reset may release the
	// driver and create a new one, then ask the new one what rate it runs at
	// (#575, Adobe Audition). The answer is the rate it chose, as long as the
	// entry still resamples and can convert between that rate and the
	// device's; otherwise the new driver starts at the device rate. The same
	// application started again opens the device at the reported rate without
	// setting one, so a choice from its last run is carried too while the
	// device still runs at the rate it ran at then.
	void AsioWrapper::adoptCarriedRate()
	{
		if (rates_ == nullptr || chosenRate_ != 0.0)
			return;
		ASIOSampleRate deviceRate = 0.0;
		if (!resamplingDeviceRate(deviceRate))
			return;
		const ApplicationRates::Recall recall = rates_->recalled(wrapperClsid_, deviceRate);
		const double carried = recall.rate;
		if (carried == 0.0)
			return;
		if (!rateplan::accepts(carried, deviceRate, options_.allowResampling))
		{
			LogF(L"ASIO wrapper: the application chose %.0f Hz before, but the device now runs at %.0f Hz and the entry cannot convert between the two; starting at the device rate",
				carried, deviceRate);
			return;
		}
		chosenRate_ = carried;
		LogF(recall.earlierRun
			? L"ASIO wrapper: the application chose %.0f Hz when it last ran, with the device at the same %.0f Hz"
			: L"ASIO wrapper: the application chose %.0f Hz with its previous driver; the device runs at %.0f Hz",
			carried, deviceRate);
	}

	ASIOBool AsioWrapper::init(void* sysHandle)
	{
		// Hosts init every listed driver to enumerate it, sometimes twice; a
		// second init on a live instance is a yes, not a restart. The
		// processor is never touched here (decision 6).
		if (state() != State::Loaded)
		{
			if (answerIsNew(Call::Init, {1}))
				LogF(L"ASIO wrapper: init again: ASIOTrue, already initialized");
			return ASIOTrue;
		}
		if (target_->init(sysHandle) == ASIOFalse)
		{
			char message[errorMessageBytes] = {};
			target_->getErrorMessage(message);
			setError(message);
			LogF(L"ASIO wrapper: init: ASIOFalse (%S)", message[0] != '\0' ? message : "no message");
			return ASIOFalse;
		}
		errorMessage_[0] = '\0';
		state_.store(State::Initialized, std::memory_order_release);
		if (answerIsNew(Call::Init, {0}))
			LogF(L"ASIO wrapper: init: ASIOTrue");
		adoptCarriedRate();
		return ASIOTrue;
	}

	void AsioWrapper::getDriverName(char* name)
	{
		// The application's name for the driver; fillFormat names the stream
		// for the engine from the target's own getDriverName instead.
		char targetName[32] = {};
		if (asciiName_ != nullptr)
			asciiName_->asciiDriverName(targetName, sizeof(targetName));
		else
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

	bool AsioWrapper::loopbackEnabled() const noexcept
	{
		return options_.loopback == loopbackBeforeConfig || options_.loopback == loopbackAfterConfig;
	}

	long AsioWrapper::firstPairInput(long inputs, long outputs) const noexcept
	{
		return inputs + (loopbackEnabled() ? outputs : 0);
	}

	ASIOError AsioWrapper::getChannels(long* numInputChannels, long* numOutputChannels)
	{
		ASIOError error = ASE_OK;
		if (!loopbackEnabled() && options_.loopbackChannels == 0)
			error = target_->getChannels(numInputChannels, numOutputChannels);
		else
		{
			long inputs = 0, outputs = 0;
			error = target_->getChannels(&inputs, &outputs);
			if (error == ASE_OK)
			{
				const long pairs = static_cast<long>(options_.loopbackChannels);
				if (numInputChannels != nullptr)
					*numInputChannels = firstPairInput(inputs, outputs) + pairs;
				if (numOutputChannels != nullptr)
					*numOutputChannels = outputs + pairs;
			}
		}
		const long in = error == ASE_OK && numInputChannels != nullptr ? *numInputChannels : -1;
		const long out = error == ASE_OK && numOutputChannels != nullptr ? *numOutputChannels : -1;
		if (answerIsNew(Call::Channels, {error, in, out}))
			LogF(L"ASIO wrapper: getChannels: in %ld out %ld, %S", in, out, resultName(error));
		return error;
	}

	// audit #566 question 8: the application compensates recording by these
	// numbers, so they include every fixed delay between its buffers and the
	// device: the wrapper's buffer, the delay of the configuration the engine
	// runs (engineLatencyFrames, device frames like the buffer, so both are
	// added before the bridge scales them) and the rate bridge. The APO path
	// does not report the configuration's delay to Windows
	// (docs/LatencyPolicy.md, "Knowing the number"). The two differ because
	// Windows schedules a stream by what it is told, while an ASIO application
	// only compensates by it.
	ASIOError AsioWrapper::getLatencies(long* inputLatency, long* outputLatency)
	{
		const ASIOError error = target_->getLatencies(inputLatency, outputLatency);
		// Before the buffers exist the driver's own figures are the answer; the
		// call is logged either way, since an application may give up on it.
		if (error == ASE_OK && state() >= State::Prepared)
		{
			if (inputLatency != nullptr && processorEnabled(Direction::Input))
			{
				*inputLatency += static_cast<long>(extraLatencyFrames_);
				*inputLatency = plusFrames(*inputLatency, processor_->engineLatencyFrames(Direction::Input));
			}
			if (outputLatency != nullptr && processorEnabled(Direction::Output))
			{
				*outputLatency += static_cast<long>(extraLatencyFrames_);
				*outputLatency = plusFrames(*outputLatency, processor_->engineLatencyFrames(Direction::Output));
			}
			if (bridge_ != nullptr)
			{
				if (inputLatency != nullptr)
					*inputLatency = static_cast<long>(std::ceil(*inputLatency * applicationRate_ / format_.sampleRate)) + static_cast<long>(bridge_->inputLatencyFrames());
				if (outputLatency != nullptr)
					*outputLatency = static_cast<long>(std::ceil(*outputLatency * applicationRate_ / format_.sampleRate)) + static_cast<long>(bridge_->outputLatencyFrames());
			}
		}
		const long in = error == ASE_OK && inputLatency != nullptr ? *inputLatency : -1;
		const long out = error == ASE_OK && outputLatency != nullptr ? *outputLatency : -1;
		if (answerIsNew(Call::Latencies, {error, in, out}))
			LogF(L"ASIO wrapper: getLatencies: in %ld out %ld, %S", in, out, resultName(error));
		return error;
	}

	ASIOError AsioWrapper::getBufferSize(long* minSize, long* maxSize, long* preferredSize, long* granularity)
	{
		// Even a host asking only for the preference needs a size the target accepts.
		long minimum = -1, maximum = -1, devicePreferred = -1, step = -1;
		const ASIOError error = target_->getBufferSize(&minimum, &maximum, &devicePreferred, &step);
		long preferred = devicePreferred;
		if (error == ASE_OK)
		{
			if (minSize != nullptr)
				*minSize = minimum;
			if (maxSize != nullptr)
				*maxSize = maximum;
			if (preferredSize != nullptr)
			{
				preferred = PreferredBuffer::preferredFor(options_.preferredBufferFrames, minimum, maximum, devicePreferred, step);
				*preferredSize = preferred;
			}
			if (granularity != nullptr)
				*granularity = step;
		}
		if (answerIsNew(Call::BufferSize, {error, minimum, maximum, preferred, step, devicePreferred}))
		{
			if (preferred != devicePreferred)
				LogF(L"ASIO wrapper: getBufferSize: min %ld max %ld preferred %ld granularity %ld, device preferred %ld, %S",
					minimum, maximum, preferred, step, devicePreferred, resultName(error));
			else
				LogF(L"ASIO wrapper: getBufferSize: min %ld max %ld preferred %ld granularity %ld, %S",
					minimum, maximum, preferred, step, resultName(error));
		}
		return error;
	}

	// The rate and buffer calls an application makes are logged, with what
	// the wrapper answered: Adobe Audition could open an entry that resamples
	// only at the device's own rate (#575), and which call it stopped at is
	// what EqualizerAPOAsio.log has to show. They are control calls, never
	// made from the buffer switch.
	ASIOError AsioWrapper::canSampleRate(ASIOSampleRate sampleRate)
	{
		ASIOSampleRate deviceRate = 0.0;
		const ASIOError result = resamplingDeviceRate(deviceRate)
			? (rateplan::accepts(sampleRate, deviceRate, options_.allowResampling) ? ASE_OK : ASE_NoClock)
			: target_->canSampleRate(sampleRate);
		if (answerIsNew(Call::CanSampleRate, {std::bit_cast<int64_t>(sampleRate), result}))
			LogF(L"ASIO wrapper: canSampleRate(%.0f): %S", sampleRate, resultName(result));
		return result;
	}

	ASIOError AsioWrapper::getSampleRate(ASIOSampleRate* sampleRate)
	{
		ASIOSampleRate deviceRate = 0.0;
		ASIOError error = ASE_OK;
		if (resamplingDeviceRate(deviceRate))
		{
			if (sampleRate == nullptr)
				error = ASE_InvalidParameter;
			else
				*sampleRate = rateplan::applicationRate(deviceRate, chosenRate_, applicationRate_, state() >= State::Prepared);
		}
		else
			error = target_->getSampleRate(sampleRate);
		const ASIOSampleRate rate = error == ASE_OK && sampleRate != nullptr ? *sampleRate : -1.0;
		if (answerIsNew(Call::SampleRate, {std::bit_cast<int64_t>(rate), error}))
			LogF(L"ASIO wrapper: getSampleRate: %.0f Hz, %S", rate, resultName(error));
		return error;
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
			if (!rateplan::accepts(sampleRate, deviceRate, options_.allowResampling))
			{
				LogF(L"ASIO wrapper: setSampleRate(%.0f) refused: the device runs at %.0f Hz and the entry %S",
					sampleRate, deviceRate, options_.allowResampling ? "cannot convert between the two" : "does not allow resampling");
				return ASE_NoClock;
			}
			const bool changed = rateplan::rateChanged(chosenRate_, applicationRate_, sampleRate);
			chosenRate_ = sampleRate;
			if (rates_ != nullptr)
				rates_->remember(wrapperClsid_, sampleRate, deviceRate);
			// What the application reads back after choosing a rate shows
			// whether the choice took, so that answer is logged again.
			forgetAnswers(Call::SampleRate);
			const bool reset = changed && state() >= State::Prepared;
			LogF(L"ASIO wrapper: setSampleRate(%.0f) with the device at %.0f Hz%S", sampleRate, deviceRate,
				reset ? "; the buffers were already created, so the application is asked to reset" : "");
			if (reset)
			{
				formatStale_.store(true, std::memory_order_release);
				if (host_.present && host_.calls.sampleRateDidChange != nullptr)
					host_.calls.sampleRateDidChange(sampleRate);
				if (host_.present && host_.supportsResetRequest)
					host_.calls.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
			}
			return ASE_OK;
		}
		const ASIOError result = target_->setSampleRate(sampleRate);
		LogF(L"ASIO wrapper: setSampleRate(%.0f) passed to the driver: %S", sampleRate, resultName(result));
		return result;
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
		const ASIOError result = [this, info]() -> ASIOError {
			if (info != nullptr && (options_.loopbackChannels != 0 || (info->isInput != ASIOFalse && loopbackEnabled())))
			{
				long inputs = 0, outputs = 0;
				ASIOError error = target_->getChannels(&inputs, &outputs);
				if (error != ASE_OK)
					return error;
				const bool input = info->isInput != ASIOFalse;
				const long first = input ? firstPairInput(inputs, outputs) : outputs;
				if (info->channel >= first)
				{
					const long pair = info->channel - first;
					if (pair >= static_cast<long>(options_.loopbackChannels))
						return ASE_InvalidParameter;
					if (options_.float64Samples)
						info->type = ASIOSTFloat64LSB;
					else
					{
						ASIOChannelInfo reference = {};
						reference.isInput = outputs == 0 ? ASIOTrue : ASIOFalse;
						error = target_->getChannelInfo(&reference);
						if (error != ASE_OK)
							return error;
						info->type = reference.type;
					}
					info->isActive = ASIOFalse;
					if (state() >= State::Prepared && static_cast<size_t>(pair) < loopbackPairs_.size())
					{
						const LoopbackPair& channels = loopbackPairs_[static_cast<size_t>(pair)];
						info->isActive = (input ? channels.input : channels.output).hostInfo != nullptr ? ASIOTrue : ASIOFalse;
					}
					info->channelGroup = 0;
					// The two ends of a pair are told apart by name (#662, #658): REW
					// lists outputs and inputs side by side.
					std::snprintf(info->name, sizeof(info->name), "EQ ASIO Loopback %s %ld", input ? "In" : "Out", pair + 1);
					return ASE_OK;
				}
				if (input && info->channel >= inputs)
				{
					ASIOChannelInfo outputInfo = {};
					outputInfo.channel = info->channel - inputs;
					outputInfo.isInput = ASIOFalse;
					error = target_->getChannelInfo(&outputInfo);
					if (error != ASE_OK)
						return error;
					info->isActive = outputInfo.isActive;
					info->channelGroup = 0;
					info->type = outputInfo.type;
					// Named after the output it copies, so it is not taken for the input
					// end of an EQ ASIO Loopback pair (#658). The output's name is cut
					// so the suffix always fits the 32 bytes of the field.
					constexpr char suffix[] = " Loopback";
					const size_t room = sizeof(info->name) - sizeof(suffix);
					const size_t length = strnlen(outputInfo.name, sizeof(outputInfo.name));
					if (length != 0)
						std::snprintf(info->name, sizeof(info->name), "%.*s%s", static_cast<int>((std::min)(length, room)), outputInfo.name, suffix);
					else
						std::snprintf(info->name, sizeof(info->name), "Out %ld%s", outputInfo.channel + 1, suffix);
					if (options_.float64Samples)
					{
						SampleCodec targetCodec;
						if (findSampleCodec(info->type, targetCodec))
							info->type = ASIOSTFloat64LSB;
					}
					return ASE_OK;
				}
			}

			const ASIOError error = target_->getChannelInfo(info);
			if (error == ASE_OK && info != nullptr && options_.float64Samples)
			{
				SampleCodec targetCodec;
				if (findSampleCodec(info->type, targetCodec))
					info->type = ASIOSTFloat64LSB;
			}
			return error;
		}();
		// The application fills only channel and isInput; the other fields are
		// the driver's answer and exist only when it succeeded.
		if (info == nullptr)
			return result;
		const bool answered = result == ASE_OK;
		if (answerIsNew(Call::ChannelInfo, {result, info->channel, info->isInput,
			answered ? info->type : -1, answered ? info->isActive : -1}))
		{
			const char* direction = info->isInput != ASIOFalse ? "in" : "out";
			if (answered)
			{
				char name[sizeof(info->name) + 1] = {};
				std::memcpy(name, info->name, sizeof(info->name));
				LogF(L"ASIO wrapper: getChannelInfo(%S %ld): type %ld, active %ld, group %ld, name \"%S\", ASE_OK",
					direction, info->channel, info->type, info->isActive, info->channelGroup, name);
			}
			else
				LogF(L"ASIO wrapper: getChannelInfo(%S %ld): %S", direction, info->channel, resultName(result));
		}
		return result;
	}

	ASIOError AsioWrapper::controlPanel()
	{
		const ASIOError error = target_->controlPanel();
		if (answerIsNew(Call::ControlPanel, {error}))
			LogF(L"ASIO wrapper: controlPanel: %S", resultName(error));
		return error;
	}

	ASIOError AsioWrapper::future(long selector, void* opt)
	{
		const ASIOError error = target_->future(selector, opt);
		if (answerIsNew(Call::Future, {selector, error}))
			LogF(L"ASIO wrapper: future(%ld): %S", selector, resultName(error));
		return error;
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
			LogF(L"ASIO wrapper: the target did not report a sample rate; following the application's rate");
		}
		return false;
	}

	long AsioWrapper::deviceBufferSize(long applicationFrames, double deviceRate)
	{
		rateplan::BufferLimits limits;
		limits.reported = target_->getBufferSize(&limits.minimum, &limits.maximum, &limits.preferred, &limits.granularity) == ASE_OK;
		return rateplan::deviceFrames(applicationFrames, applicationRate_, deviceRate, limits);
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

	bool AsioWrapper::silenceWhileStale(bool stale) const noexcept
	{
		// audit #566 TD-94: without resampling, createBuffers makes the two rates
		// equal. needsBridge compares those rates, and prepareBridge has only that
		// caller. switchBuffers enters switchBridge only when a bridge exists, so
		// bridge streams always have streamResampling_ set and share this rule.
		return streamResampling_.load(std::memory_order_acquire) && stale;
	}

	template<class Fill>
	double** AsioWrapper::processBlock(Direction direction, bool stale, Fill&& fill) noexcept
	{
		if (!processorEnabled(direction) || processorGone_.load(std::memory_order_acquire))
			return nullptr;
		if (stale)
		{
			stats_.staleBlocks++;
			return nullptr;
		}
		double** planes = processor_->planes(direction);
		if (planes == nullptr)
			return nullptr;
		fill(planes);
		const uint64_t started = static_cast<uint64_t>(Clock::ticks());
		const Outcome outcome = processor_->process(direction);
		account(direction, outcome, started);
		return planesCarryAudio(outcome) ? planes : nullptr;
	}

	double** AsioWrapper::processBridge(Direction direction, bool silent) noexcept
	{
		const unsigned slot = slotOf(direction);
		double** original = devicePlanes_[slot].pointers.data();
		double** planes = processBlock(direction, silent, [&](double** block) noexcept {
			for (size_t channel = 0; channel < devicePlanes_[slot].pointers.size(); channel++)
				std::copy_n(original[channel], deviceFrames_, block[channel]);
		});
		return planes != nullptr ? planes : original;
	}

	void AsioWrapper::switchBridge(long index, ASIOBool direct, const ASIOTime* time) noexcept
	{
		const bool silent = silenceWhileStale(formatStale_.load(std::memory_order_acquire));
		for (const Channel& channel : channels_)
		{
			if (channel.input && channel.targetBuffers[index] != nullptr)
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
			// A period that needs several application buffers checks before
			// each one: stop() may have begun during the one before (#658).
			if (stopping_.load(std::memory_order_acquire) || state() != State::Running)
			{
				silenceTargetOutput(index);
				devicePeriods_++;
				return;
			}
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
			fillLoopbackInput(applicationIndex_, silent);
			applicationEntries_.fetch_add(1, std::memory_order_relaxed);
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
			applicationReturns_.fetch_add(1, std::memory_order_relaxed);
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
			captureLoopbackPairs(applicationIndex_, silent);
			captureBridgeLoopback();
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
			targetInfos_.clear();
			targetInfos_.reserve(channels_.size());
			loopbackPairs_.resize(options_.loopbackChannels);
			if (loopbackEnabled())
			{
				loopbackChannels_.assign(static_cast<size_t>(outputs), HostChannel());
				loopbackSamples_.assign(static_cast<size_t>(outputs) * static_cast<size_t>(bufferSize), 0.0);
			}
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
		}
		for (long output = 0; output < static_cast<long>(loopbackChannels_.size()); output++)
			loopbackChannels_[static_cast<size_t>(output)].hostCodec = channels_[static_cast<size_t>(inputs + output)].hostCodec;

		const SampleCodec& pairCodec = channels_[outputs == 0 ? 0 : static_cast<size_t>(inputs)].hostCodec;
		for (LoopbackPair& pair : loopbackPairs_)
			pair.input.hostCodec = pair.output.hostCodec = pairCodec;

		for (long i = 0; i < numChannels; i++)
		{
			ASIOBufferInfo& info = bufferInfos[i];
			const bool input = info.isInput != ASIOFalse;
			const long first = input ? firstPairInput(inputs, outputs) : outputs;
			if (info.channelNum < 0 || info.channelNum >= first + static_cast<long>(loopbackPairs_.size()))
			{
				releaseChannels();
				return ASE_InvalidParameter;
			}

			HostChannel* channel = nullptr;
			if (info.channelNum >= first)
			{
				LoopbackPair& pair = loopbackPairs_[static_cast<size_t>(info.channelNum - first)];
				channel = input ? &pair.input : &pair.output;
			}
			else if (input && info.channelNum >= inputs)
				channel = &loopbackChannels_[static_cast<size_t>(info.channelNum - inputs)];
			else
				channel = &channels_[static_cast<size_t>(input ? info.channelNum : inputs + info.channelNum)];
			if (channel->hostInfo != nullptr)
			{
				releaseChannels();
				return ASE_InvalidParameter;
			}
			channel->hostInfo = &info;
			const size_t bytes = static_cast<size_t>(channel->hostCodec.bytesPerSample) * static_cast<size_t>(bufferSize);
			for (void*& buffer : channel->hostBuffers)
			{
				buffer = new(std::nothrow) unsigned char[bytes];
				if (buffer == nullptr)
				{
					releaseChannels();
					return ASE_NoMemory;
				}
				std::memset(buffer, 0, bytes);
			}
		}
		try
		{
			for (LoopbackPair& pair : loopbackPairs_)
			{
				if (pair.input.hostInfo != nullptr)
					pair.previous.resize(static_cast<size_t>(pairCodec.bytesPerSample) * static_cast<size_t>(bufferSize));
			}
		}
		catch (const std::exception&)
		{
			releaseChannels();
			return ASE_NoMemory;
		}
		chooseTargetChannels();
		return ASE_OK;
	}

	void AsioWrapper::chooseTargetChannels() noexcept
	{
		// A configuration can send sound to any output, so every output is
		// opened. An input nobody reads costs the driver and the switch the same
		// work as one in use (#696: 20 idle inputs on a playback entry).
		for (Channel& channel : channels_)
			channel.opened = !channel.input || options_.processInput || channel.hostInfo != nullptr;
		// An application that opens only loopback pairs on a capture-only device
		// still runs on that device's buffer switch.
		if (std::none_of(channels_.begin(), channels_.end(), [](const Channel& channel) {return channel.opened;}))
			channels_.front().opened = true;
		for (const Channel& channel : channels_)
		{
			if (!channel.opened)
				continue;
			ASIOBufferInfo info = {};
			info.isInput = channel.input ? ASIOTrue : ASIOFalse;
			info.channelNum = channel.index;
			targetInfos_.push_back(info);      // prepareChannels reserved one per channel
		}
	}

	void AsioWrapper::captureLoopbackPairs(long index, bool silent) noexcept
	{
		// Both ends use the same codec. Keep even the bits a conversion
		// through the processor's double planes would discard.
		for (LoopbackPair& pair : loopbackPairs_)
		{
			if (pair.previous.empty() || pair.output.hostBuffers[index] == nullptr)
				continue;
			if (silent)
				std::fill(pair.previous.begin(), pair.previous.end(), 0);
			else
				std::memcpy(pair.previous.data(), pair.output.hostBuffers[index], pair.previous.size());
		}
	}

	void AsioWrapper::fillLoopbackInput(long index, bool silent) noexcept
	{
		for (const LoopbackPair& pair : loopbackPairs_)
		{
			if (pair.previous.empty())
				continue;
			if (silent)
				std::memset(pair.input.hostBuffers[index], 0, pair.previous.size());
			else
				std::memcpy(pair.input.hostBuffers[index], pair.previous.data(), pair.previous.size());
		}
		for (size_t output = 0; output < loopbackChannels_.size(); output++)
		{
			HostChannel& loopback = loopbackChannels_[output];
			if (loopback.hostBuffers[index] == nullptr)
				continue;
			const size_t offset = output * static_cast<size_t>(applicationFrames_);
			loopback.hostCodec.fromDouble(&loopbackSamples_[offset], loopback.hostBuffers[index], static_cast<unsigned>(applicationFrames_));
		}
	}

	void AsioWrapper::captureDirectLoopback(long index) noexcept
	{
		for (size_t output = 0; output < loopbackChannels_.size(); output++)
		{
			const Channel& channel = channels_[static_cast<size_t>(inputCount_) + output];
			const size_t offset = output * static_cast<size_t>(applicationFrames_);
			if (options_.loopback == loopbackBeforeConfig)
			{
				if (channel.hostBuffers[index] != nullptr)
					channel.hostCodec.toDouble(channel.hostBuffers[index], &loopbackSamples_[offset], static_cast<unsigned>(applicationFrames_));
				else
					std::fill_n(loopbackSamples_.begin() + offset, applicationFrames_, 0.0);
			}
			else
			{
				channel.targetCodec.toDouble(channel.targetBuffers[index], &loopbackSamples_[offset], static_cast<unsigned>(applicationFrames_));
			}
		}
	}

	void AsioWrapper::captureBridgeLoopback() noexcept
	{
		if (options_.loopback == loopbackAfterConfig)
		{
			// After-configuration output exists only at the device rate, so this application-rate path stays silent.
			std::fill(loopbackSamples_.begin(), loopbackSamples_.end(), 0.0);
			return;
		}
		for (size_t output = 0; output < loopbackChannels_.size(); output++)
		{
			const size_t offset = output * static_cast<size_t>(applicationFrames_);
			std::copy_n(applicationPlanes_[outputSlot].pointers[output], applicationFrames_, loopbackSamples_.begin() + offset);
		}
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
			LogF(L"ASIO wrapper: a callback from the driver was still running 2 s after %S; its buffers are kept, not freed", during);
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

	template<class Visit>
	void AsioWrapper::forEachHostChannel(Visit&& visit) noexcept
	{
		for (Channel& channel : channels_)
			visit(channel);
		for (HostChannel& loopback : loopbackChannels_)
			visit(loopback);
		for (LoopbackPair& pair : loopbackPairs_)
		{
			visit(pair.input);
			visit(pair.output);
		}
	}

	void AsioWrapper::releaseChannels() noexcept
	{
		detachHostBufferInfos();
		forEachHostChannel([](HostChannel& channel) {
			for (void*& buffer : channel.hostBuffers)
			{
				delete[] static_cast<unsigned char*>(buffer);
				buffer = nullptr;
			}
		});
		bridge_.reset();
		for (unsigned slot = 0; slot < directionCount; slot++)
		{
			applicationPlanes_[slot] = Planes();
			devicePlanes_[slot] = Planes();
		}
		channels_.clear();
		targetInfos_.clear();
		std::vector<LoopbackPair>().swap(loopbackPairs_);
		std::vector<HostChannel>().swap(loopbackChannels_);
		std::vector<double>().swap(loopbackSamples_);
		for (unsigned slot = 0; slot < directionCount; slot++)
			std::vector<double>().swap(conversion_[slot]);
		inputCount_ = 0;
		outputCount_ = 0;
	}

	void AsioWrapper::detachHostBufferInfos() noexcept
	{
		// The host's array is ours to write only during createBuffers. A failed
		// create hands the pointers back cleared; disposeBuffers only forgets
		// the array, because the host may have freed it already. JAsioHost,
		// which REW uses, frees it before it calls disposeBuffers, and writing
		// the two null pointers there damaged REW's heap: REW crashed when a
		// new measurement reopened the driver (#658).
		const bool live = hostArrayLive_;
		forEachHostChannel([live](HostChannel& channel) {
			if (channel.hostInfo != nullptr)
			{
				if (live)
				{
					channel.hostInfo->buffers[0] = nullptr;
					channel.hostInfo->buffers[1] = nullptr;
				}
				channel.hostInfo = nullptr;
			}
		});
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

	bool AsioWrapper::fillFormat(long bufferSize, ASIOSampleRate rate)
	{
		format_ = StreamFormat();
		if (!(rate > 0.0) && (target_->getSampleRate(&rate) != ASE_OK || !(rate > 0.0)))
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
		for (const Channel& channel : channels_)
		{
			if (!channel.input)
				format_.outputPcmBits = coarsestPcmBits(format_.outputPcmBits, channel.targetCodec.type);
		}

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
		hostArrayLive_ = true;
		const ASIOError result = openBuffers(bufferInfos, numChannels, bufferSize, callbacks);
		hostArrayLive_ = false;
		if (result == ASE_OK)
		{
			LogF(L"ASIO wrapper: createBuffers(%ld channels, %ld frames): ASE_OK, the application at %.0f Hz, the device at %.0f Hz with %ld frames",
				numChannels, bufferSize, applicationRate_, format_.sampleRate, deviceFrames_);
			LogF(L"ASIO wrapper: the application takes time info %S, reset requests %S, latency changes %S",
				host_.supportsTimeInfo ? "yes" : "no", host_.supportsResetRequest ? "yes" : "no",
				host_.supportsLatenciesChanged ? "yes" : "no");
		}
		else
			LogF(L"ASIO wrapper: createBuffers(%ld channels, %ld frames): %S (%S)",
				numChannels, bufferSize, resultName(result), errorMessage_[0] != '\0' ? errorMessage_ : "no message");
		return result;
	}

	ASIOError AsioWrapper::openBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks)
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
			applicationRate_ = rateplan::applicationRate(deviceRate, chosenRate_, applicationRate_, false);
			if (rateplan::needsBridge(applicationRate_, deviceRate))
			{
				if (!rateplan::convertible(applicationRate_, deviceRate))
				{
					setError("EQ APO XT cannot convert between the application and device sample rates");
					return ASE_NoClock;
				}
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

		auto unwind = [this](bool closeProcessor) noexcept {
			if (retireCallbacks("a failed createBuffers"))
				finishBufferCleanup(true, closeProcessor);
			else
				deferBufferCleanup(true, closeProcessor);
		};

		for (size_t target = 0; Channel& channel : channels_)
		{
			if (!channel.opened)
				continue;
			const ASIOBufferInfo& info = targetInfos_[target++];
			// A wrapped driver can report success with a missing half; the bridge and
			// loopback read both unconditionally (testMissingDriverBuffer, audit #711 TD-201).
			if (!info.buffers[0] || !info.buffers[1])
			{
				unwind(false);
				setError("The wrapped driver did not provide both buffers for every channel");
				return ASE_HWMalfunction;
			}
			channel.targetBuffers[0] = info.buffers[0];
			channel.targetBuffers[1] = info.buffers[1];
		}
		forEachHostChannel([](HostChannel& channel) {
			if (channel.hostInfo != nullptr)
			{
				channel.hostInfo->buffers[0] = channel.hostBuffers[0];
				channel.hostInfo->buffers[1] = channel.hostBuffers[1];
			}
		});

		// audit #566 TD-93: frame selection and conversion use the same device
		// rate snapshot. Only an unavailable initial rate needs a late query.
		if (!fillFormat(deviceFrames_, resampling ? deviceRate : 0.0))
		{
			unwind(false);
			return ASE_HWMalfunction;
		}

		if (!resampling)
			applicationRate_ = format_.sampleRate;
		try
		{
			if (rateplan::needsBridge(applicationRate_, format_.sampleRate))
				prepareBridge();
		}
		catch (const std::exception&)
		{
			unwind(false);
			setError("Could not prepare the sample rate bridge");
			return ASE_NoMemory;
		}

		if (bridge_ == nullptr && deviceFrames_ != applicationFrames_)
		{
			unwind(false);
			setError("The unconverted stream has mismatched application and device buffer sizes");
			return ASE_HWMalfunction;
		}

		OpenReport report;
		try
		{
			report = processor_->open(format_, options_);
		}
		catch (const std::exception& e)
		{
			LogF(L"ASIO wrapper: stream processor open threw a C++ exception: %S", e.what());
			report.status = OpenReport::Status::Unavailable;
			copyErrorMessage(report.message, "EQ APO XT engine host failed while opening the stream");
		}
		catch (...)
		{
			LogF(L"ASIO wrapper: stream processor open threw an exception of unknown type");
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
		// What getLatencies reports from now on; the buffer switch announces
		// only a later change.
		for (unsigned slot = 0; slot < directionCount; slot++)
		{
			const Direction direction = static_cast<Direction>(slot);
			seenEngineLatency_[slot] = processorEnabled(direction) ? processor_->engineLatencyFrames(direction) : 0;
		}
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
		{
			LogF(L"ASIO wrapper: disposeBuffers: ASE_InvalidMode, no buffers were created");
			return ASE_InvalidMode;
		}
		LogF(L"ASIO wrapper: disposeBuffers");
		const double staleRate = staleDeviceRate_.exchange(0.0, std::memory_order_relaxed);
		if (staleRate > 0.0)
			LogF(L"ASIO wrapper: the device reported %.1f Hz while the entry was converting to %.1f Hz; it stayed silent until the application reopened it",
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
		{
			LogF(L"ASIO wrapper: start: ASE_InvalidMode, %S", state() == State::Running ? "already running" : "no buffers were created");
			return ASE_InvalidMode;
		}
		if (processorGone_.load(std::memory_order_acquire))
		{
			setError("EQ APO XT engine host went away; reopen the device");
			LogF(L"ASIO wrapper: start: ASE_HWMalfunction, the engine host went away");
			return ASE_HWMalfunction;
		}
		stopping_.store(false, std::memory_order_release);
		deviceSwitches_.store(0, std::memory_order_relaxed);
		applicationEntries_.store(0, std::memory_order_relaxed);
		applicationReturns_.store(0, std::memory_order_relaxed);
		outputReadyCalls_.store(0, std::memory_order_relaxed);
		pendingOutputIndex_.store(-1, std::memory_order_release);
		std::fill(loopbackSamples_.begin(), loopbackSamples_.end(), 0.0);
		for (LoopbackPair& pair : loopbackPairs_)
			std::fill(pair.previous.begin(), pair.previous.end(), 0);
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
		{
			state_.store(State::Prepared, std::memory_order_release);
			LogF(L"ASIO wrapper: start: the driver answered %S", resultName(error));
		}
		else
			LogF(L"ASIO wrapper: start: ASE_OK");
		return error;
	}

	ASIOError AsioWrapper::stop()
	{
		if (state() != State::Running)
		{
			LogF(L"ASIO wrapper: stop: ASE_InvalidMode, not running");
			return ASE_InvalidMode;
		}
		// From here no device period calls the application. The target ends
		// its thread only between periods, and the period under way when stop
		// is called used to run to its end and enter the application's
		// bufferSwitch while the application was inside ASIOStop. foobar2000's
		// ASIO host then never got stop back: its playback stopped with the
		// device repeating its last buffer as a loud hum, after about ten seeks
		// at 512 samples (#658). The flag cannot cover a switch that has
		// already passed the check; that one returns as before.
		stopping_.store(true, std::memory_order_release);
		// Logged before the driver is asked to stop: a driver whose stop waits
		// for its callback thread never returns while the application is stuck
		// in bufferSwitch, and that is the case these counts tell apart (one
		// more entry than returns). No switches means the device never called
		// back. With resampling the device's count differs from the
		// application's in a healthy stream, so only entries and returns are
		// compared.
		const uint64_t entered = applicationEntries_.load(std::memory_order_relaxed);
		const uint64_t returned = applicationReturns_.load(std::memory_order_relaxed);
		LogF(L"ASIO wrapper: stop requested after %llu buffer switches from the device; the application's bufferSwitch "
			L"was entered %llu times and returned %llu times%S, and it called outputReady %llu times",
			static_cast<unsigned long long>(deviceSwitches_.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(entered), static_cast<unsigned long long>(returned),
			entered > returned ? " (one is still inside)" : "",
			static_cast<unsigned long long>(outputReadyCalls_.load(std::memory_order_relaxed)));
		const ASIOError error = target_->stop();
		state_.store(State::Prepared, std::memory_order_release);
		// Messages reach the application again; switches stop at the state.
		stopping_.store(false, std::memory_order_release);
		// The device's callbacks have ended, so the block counts are final.
		const unsigned out = slotOf(Direction::Output);
		const unsigned in = slotOf(Direction::Input);
		LogF(L"ASIO wrapper: stop: %S; blocks out %llu in %llu, late out %llu in %llu, gone out %llu in %llu",
			resultName(error), static_cast<unsigned long long>(stats_.blocks[out]), static_cast<unsigned long long>(stats_.blocks[in]),
			static_cast<unsigned long long>(stats_.late[out]), static_cast<unsigned long long>(stats_.late[in]),
			static_cast<unsigned long long>(stats_.gone[out]), static_cast<unsigned long long>(stats_.gone[in]));
		return error;
	}

	ASIOError AsioWrapper::outputReady()
	{
		if (state() == State::Running)
			outputReadyCalls_.fetch_add(1, std::memory_order_relaxed);
		else if (answerIsNew(Call::OutputReady, {static_cast<int64_t>(state())}))
			LogF(L"ASIO wrapper: outputReady called before start");
		hostUsesOutputReady_.store(true, std::memory_order_release);
		if (bridge_ != nullptr)
			return targetOutputReady_;
		const long index = pendingOutputIndex_.exchange(-1, std::memory_order_acq_rel);
		if (index >= 0)
		{
			// While stop() runs, or once the application stopped from inside
			// its callback, the half is silenced rather than processed:
			// processing can wait on the engine host, and the half must not
			// keep what it held two periods before (#658). After
			// disposeBuffers there is no half to touch.
			const State now = state();
			if (now == State::Running && !stopping_.load(std::memory_order_acquire))
				runDirect(Direction::Output, index);
			else if (now == State::Running || now == State::Prepared)
				silenceTargetOutput(index);
		}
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
		if (stopping_.load(std::memory_order_acquire))
		{
			silenceTargetOutput(index);
			return;
		}
		deviceSwitches_.fetch_add(1, std::memory_order_relaxed);

		if (bridge_ != nullptr)
		{
			switchBridge(index, direct, time);
			if (!stopping_.load(std::memory_order_acquire))
				announceLatencyChange();
			return;
		}
		runDirect(Direction::Input, index);
		// Processing the input can wait on the engine host; stop() may have
		// begun meanwhile (#658).
		if (stopping_.load(std::memory_order_acquire) || state() != State::Running)
		{
			silenceTargetOutput(index);
			return;
		}

		pendingOutputIndex_.store(index, std::memory_order_release);
		applicationEntries_.fetch_add(1, std::memory_order_relaxed);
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
		applicationReturns_.fetch_add(1, std::memory_order_relaxed);

		// stop() began while the application was in this callback, or the
		// application stopped from inside it: the half plays silence, not
		// whatever it held from two periods before, and no message follows.
		if (stopping_.load(std::memory_order_acquire) || state() != State::Running)
		{
			pendingOutputIndex_.store(-1, std::memory_order_release);
			silenceTargetOutput(index);
			return;
		}
		if (!hostUsesOutputReady_.load(std::memory_order_acquire))
		{
			const long pending = pendingOutputIndex_.exchange(-1, std::memory_order_acq_rel);
			if (pending == index)
				runDirect(Direction::Output, index);
		}
		// Here, not after the output's process(): a host that calls outputReady
		// has its output processed inside its own bufferSwitch, and the message
		// waits until that callback has returned.
		announceLatencyChange();
	}

	void AsioWrapper::silenceTargetOutput(long index) noexcept
	{
		for (const Channel& channel : channels_)
		{
			if (!channel.input && channel.targetBuffers[index] != nullptr)
				std::memset(channel.targetBuffers[index], 0,
					static_cast<size_t>(channel.targetCodec.bytesPerSample) * static_cast<size_t>(deviceFrames_));
		}
	}

	void AsioWrapper::announceLatencyChange() noexcept
	{
		bool changed = false;
		for (unsigned slot = 0; slot < directionCount; slot++)
		{
			const Direction direction = static_cast<Direction>(slot);
			if (!processorEnabled(direction))
				continue;
			const uint32_t frames = processor_->engineLatencyFrames(direction);
			if (frames != seenEngineLatency_[slot])
			{
				seenEngineLatency_[slot] = frames;
				changed = true;
			}
		}
		// A host without the message reads the new figure at its next getLatencies.
		if (changed && host_.present && host_.supportsLatenciesChanged)
			host_.calls.asioMessage(kAsioLatenciesChanged, 0, nullptr, nullptr);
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

	void AsioWrapper::runDirect(Direction direction, long index) noexcept
	{
		const bool input = direction == Direction::Input;
		const size_t first = input ? 0 : static_cast<size_t>(inputCount_);
		const size_t end = input ? static_cast<size_t>(inputCount_) : channels_.size();
		const bool stale = formatStale_.load(std::memory_order_acquire);
		const bool silent = silenceWhileStale(stale);
		// The application can have inputs on a playback-only target, or
		// outputs on a capture-only target. Neither needs a device plane.
		if (input)
			fillLoopbackInput(index, silent);
		else
			captureLoopbackPairs(index, silent);
		if (first == end)
			return;
		double** planes = processBlock(direction, stale, [&](double** block) noexcept {
			for (size_t i = first; i < end; i++)
			{
				const Channel& channel = channels_[i];
				const void* source = input ? channel.targetBuffers[index] : channel.hostBuffers[index];
				if (source != nullptr)
				{
					const SampleCodec& codec = input ? channel.targetCodec : channel.hostCodec;
					codec.toDouble(source, block[i - first], static_cast<unsigned>(deviceFrames_));
				}
				else
					std::memset(block[i - first], 0, sizeof(double) * static_cast<size_t>(deviceFrames_));
			}
		});
		for (size_t i = first; i < end; i++)
		{
			const Channel& channel = channels_[i];
			void* destination = input ? channel.hostBuffers[index] : channel.targetBuffers[index];
			if (destination == nullptr)
				continue;
			const SampleCodec& to = input ? channel.hostCodec : channel.targetCodec;
			if (planes != nullptr)
				to.fromDouble(planes[i - first], destination, static_cast<unsigned>(deviceFrames_));
			else
			{
				const void* source = input ? channel.targetBuffers[index] : channel.hostBuffers[index];
				if (!silent && source != nullptr)
				{
					const SampleCodec& from = input ? channel.targetCodec : channel.hostCodec;
					copyOriginal(direction, from, source, to, destination);
				}
				else
					std::memset(destination, 0, static_cast<size_t>(to.bytesPerSample) * static_cast<size_t>(deviceFrames_));
			}
		}
		if (!input)
			captureDirectLoopback(index);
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
		if (host_.present && host_.supportsResetRequest && !stopping_.load(std::memory_order_acquire))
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
		// While stop() runs the application is not called, not even with a
		// message: it may wait in ASIOStop for what the message would need
		// (#658). The stale format stays marked.
		if (stopping_.load(std::memory_order_acquire))
			return;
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
		if (stopping_.load(std::memory_order_acquire))
			return 0;
		if (host_.present && host_.calls.asioMessage != nullptr)
			return host_.calls.asioMessage(selector, value, message, opt);
		return 0;
	}
}
