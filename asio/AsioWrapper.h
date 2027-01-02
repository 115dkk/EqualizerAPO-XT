/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The ASIO wrapper: the driver a DAW loads. Toward the DAW it is an IASIO;
	behind it sits the real hardware driver (the target) and, at the processor
	seam, whatever transforms the audio (docs/architecture/asio-host-study.md,
	section 10). The wrapper owns the DAW-facing buffers, opens every output
	of the target, and every input too when the entry processes them, so the
	engine sees the whole device. It converts between the target buffers, the
	processor's double planes and the application buffers at its edge, and
	forwards every IASIO call it has no opinion about.

	State machine (DAW control thread):

	  Loaded -init-> Initialized -createBuffers-> Prepared -start-> Running
	  Running -stop-> Prepared -disposeBuffers-> Initialized

	A call out of order answers ASE_InvalidMode and never reaches the target.
	createBuffers is the readiness barrier: the target's buffers are created
	first (so rate, channel counts and buffer size are final), then the
	processor is opened, and a processor that does not become ready makes
	createBuffers fail loudly with ASE_HWMalfunction. There is no silent
	unprocessed start.

	Per buffer switch (the target's thread): target input -> planes ->
	process(Input) -> DAW input; DAW bufferSwitch; DAW output -> planes ->
	process(Output) -> target output. A host that calls outputReady() gets its
	output committed there; one that does not gets it committed when its
	bufferSwitch returns.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "asio/ApplicationRates.h"
#include "asio/AsioSdk.h"
#include "asio/CallbackTrampolines.h"
#include "asio/ComObject.h"
#include "asio/DriverNameText.h"
#include "asio/HostCallbacks.h"
#include "asio/RateBridge.h"
#include "asio/SampleCodec.h"
#include "asio/StreamProcessor.h"
#include "platform/windows/ComPtr.h"

namespace eapo::asio
{
	class AsioWrapper final : public ComObject<AsioWrapper, IASIO>, public ITargetCallbackSink
	{
	public:
		enum class State : uint32_t
		{
			Loaded,
			Initialized,
			Prepared,
			Running
		};

		// `target` is AddRef'd for the wrapper's lifetime. `wrapperClsid` is the
		// IID the DAW will QueryInterface with (ASIO's IID == CLSID quirk);
		// `targetClsid` is what the engine's Device: line sees as the GUID.
		// `asciiName`, when given, is the same object as `target` and names
		// the driver for the application (the WASAPI target, #575).
		// `rates`, when given, outlives the wrapper and carries the rate the
		// application chose for this entry to the next wrapper, in this
		// process or, through its store, the next run (#575).
		AsioWrapper(IASIO* target, const GUID& wrapperClsid, const std::wstring& targetClsid,
			StreamOptions options, std::unique_ptr<IStreamProcessor> processor,
			drivername::IAsciiDriverName* asciiName = nullptr, ApplicationRates* rates = nullptr);
		~AsioWrapper() override;

		AsioWrapper(const AsioWrapper&) = delete;
		AsioWrapper& operator=(const AsioWrapper&) = delete;

		// IUnknown
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override;

		// IASIO
		ASIOBool init(void* sysHandle) override;
		void getDriverName(char* name) override;
		long getDriverVersion() override;
		void getErrorMessage(char* string) override;
		ASIOError start() override;
		ASIOError stop() override;
		ASIOError getChannels(long* numInputChannels, long* numOutputChannels) override;
		ASIOError getLatencies(long* inputLatency, long* outputLatency) override;
		ASIOError getBufferSize(long* minSize, long* maxSize, long* preferredSize, long* granularity) override;
		ASIOError canSampleRate(ASIOSampleRate sampleRate) override;
		ASIOError getSampleRate(ASIOSampleRate* sampleRate) override;
		ASIOError setSampleRate(ASIOSampleRate sampleRate) override;
		ASIOError getClockSources(ASIOClockSource* clocks, long* numSources) override;
		ASIOError setClockSource(long reference) override;
		ASIOError getSamplePosition(ASIOSamples* sPos, ASIOTimeStamp* tStamp) override;
		ASIOError getChannelInfo(ASIOChannelInfo* info) override;
		ASIOError createBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks) override;
		ASIOError disposeBuffers() override;
		ASIOError controlPanel() override;
		ASIOError future(long selector, void* opt) override;
		ASIOError outputReady() override;

		// Observation for the probe and the tests. stats() is only stable
		// while no buffer switch is running (Prepared/Initialized).
		State state() const noexcept {return state_.load(std::memory_order_acquire);}
		const StreamStats& stats() const noexcept {return stats_;}
		const StreamFormat& format() const noexcept {return format_;}
		const IStreamProcessor* processor() const noexcept {return processor_.get();}

		static long instanceCount() noexcept;

	private:
		struct HostChannel
		{
			SampleCodec hostCodec;     // what the application's buffers hold: the target's type, or Float64LSB with float64Samples
			void* hostBuffers[2] = {nullptr, nullptr};   // owned; nullptr when the DAW did not open the channel
			ASIOBufferInfo* hostInfo = nullptr;          // the DAW's entry; written only inside createBuffers (hostArrayLive_)
		};

		struct Channel : HostChannel
		{
			bool input = false;
			long index = 0;                   // channel number on the target
			SampleCodec targetCodec;   // what the target's buffers hold
			bool opened = false;              // asked of the target; see chooseTargetChannels
			void* targetBuffers[2] = {nullptr, nullptr};   // nullptr while not opened
		};

		struct LoopbackPair
		{
			HostChannel input, output;
			std::vector<unsigned char> previous; // one application period, in the application's sample type
		};

		// ITargetCallbackSink
		void onBufferSwitch(long doubleBufferIndex, ASIOBool directProcess) noexcept override;
		ASIOTime* onBufferSwitchTimeInfo(ASIOTime* params, long doubleBufferIndex, ASIOBool directProcess) noexcept override;
		void onSampleRateDidChange(ASIOSampleRate rate) noexcept override;
		long onAsioMessage(long selector, long value, void* message, double* opt) noexcept override;

		ASIOError prepareChannels(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize);
		// Fills targetInfos_, in the order of channels_, with the channels the
		// target is asked for.
		void chooseTargetChannels() noexcept;
		bool loopbackEnabled() const noexcept;
		long firstPairInput(long inputs, long outputs) const noexcept;
		template<class Visit> void forEachHostChannel(Visit&& visit) noexcept;
		void fillLoopbackInput(long index, bool silent) noexcept;
		void captureLoopbackPairs(long index, bool silent) noexcept;
		void captureDirectLoopback(long index) noexcept;
		void captureBridgeLoopback() noexcept;
		void releaseChannels() noexcept;
		void detachHostBufferInfos() noexcept;
		ASIOError finishBufferCleanup(bool disposeTarget, bool closeProcessor) noexcept;
		void deferBufferCleanup(bool disposeTarget, bool closeProcessor) noexcept;
		// Unbinds the callback slot and waits up to two seconds for a
		// callback already inside to leave. False when one is still inside;
		// the caller must then not free what that callback may touch.
		bool retireCallbacks(const char* during) noexcept;
		bool planesCarryAudio(Outcome outcome) const noexcept;
		bool releaseQuarantine() noexcept;
		bool fillFormat(long bufferSize, ASIOSampleRate rate);
		void setError(const char* message) noexcept;

		bool resamplingDeviceRate(ASIOSampleRate& rate);
		// createBuffers without the log line createBuffers writes.
		ASIOError openBuffers(ASIOBufferInfo* bufferInfos, long numChannels, long bufferSize, ASIOCallbacks* callbacks);
		void deviceRateReported(ASIOSampleRate rate) noexcept;
		long deviceBufferSize(long applicationFrames, double deviceRate);
		void prepareBridge();
		void switchBridge(long index, ASIOBool direct, const ASIOTime* time) noexcept;
		double** processBridge(Direction direction, bool silent) noexcept;
		void applicationTime(AsioTimeInfo& result, const ASIOSamples& position, const ASIOTimeStamp& stamp) const noexcept;
		void switchBuffers(long index, ASIOBool direct, ASIOTime* time) noexcept;
		void runDirect(Direction direction, long index) noexcept;
		bool silenceWhileStale(bool stale) const noexcept;
		// Runs the processor on one block of one direction. fill(planes) puts the block
		// into the processor's planes. Returns the planes when they carry processed
		// audio, nullptr when the caller must use the original block: the direction is
		// off, the processor is gone, the format is stale, there are no planes, or the
		// outcome carries no audio. Real-time: no allocation, no lock, no logging.
		template<class Fill> double** processBlock(Direction direction, bool stale, Fill&& fill) noexcept;
		// Original audio from one buffer of a channel to the other when no processed block is used.
		void copyOriginal(Direction direction, const SampleCodec& from, const void* source,
			const SampleCodec& to, void* destination) noexcept;
		void account(Direction direction, Outcome outcome, uint64_t startTick) noexcept;
		bool processorEnabled(Direction direction) const noexcept;
		// Buffer-switch thread, after stop() began: zeroes the output half the
		// target is about to play. No lock, allocation or logging.
		void silenceTargetOutput(long index) noexcept;
		// Buffer-switch thread, once the host's bufferSwitch of the period has
		// returned: sends kAsioLatenciesChanged once when the configuration
		// delay of an enabled direction differs from the one last seen. No
		// lock, allocation or logging.
		void announceLatencyChange() noexcept;

		// What the application asked and what the wrapper answered goes to
		// EqualizerAPOAsio.log (#575: Adobe Audition stopped somewhere no log
		// showed). Each answer is logged once per instance, since hosts ask the
		// same questions every time they list the drivers, and only while no
		// stream runs, so a call made from the audio thread writes nothing.
		enum class Call : unsigned
		{
			Init, Channels, BufferSize, CanSampleRate, SampleRate, ChannelInfo, Latencies, Future, OutputReady, ControlPanel,
			Count
		};
		bool answerIsNew(Call call, std::initializer_list<int64_t> answer) noexcept;
		void forgetAnswers(Call call) noexcept;
		void adoptCarriedRate();

		winutil::ComPtr<IASIO> target_;
		drivername::IAsciiDriverName* asciiName_ = nullptr;   // part of target_, lives as long
		ApplicationRates* rates_ = nullptr;                   // outlives every wrapper of the entry
		// A table per kind of call, so a device of many channels filling the
		// channel answers does not silence the calls after them.
		static constexpr size_t answersPerCall = 32;
		std::mutex answersMutex_;
		uint64_t loggedAnswers_[static_cast<size_t>(Call::Count)][answersPerCall] = {};
		size_t loggedAnswerCount_[static_cast<size_t>(Call::Count)] = {};
		// Counted on the buffer-switch thread for the lines stop() writes: the
		// device's buffer switches, the application's bufferSwitch calls entered
		// and returned (the two differ only while one is inside; with
		// resampling the device's count differs from them anyway), and its
		// outputReady calls.
		std::atomic<uint64_t> deviceSwitches_{0};
		std::atomic<uint64_t> applicationEntries_{0};
		std::atomic<uint64_t> applicationReturns_{0};
		std::atomic<uint64_t> outputReadyCalls_{0};
		GUID wrapperClsid_;
		std::wstring targetClsid_;
		StreamOptions options_;
		std::unique_ptr<IStreamProcessor> processor_;

		std::atomic<State> state_{State::Loaded};
		char errorMessage_[errorMessageBytes] = {};

		HostCallbacks host_;
		std::atomic<bool> hostUsesOutputReady_{false};
		std::atomic<long> pendingOutputIndex_{-1};
		std::atomic<bool> formatStale_{false};
		// The device rate that silenced a resampling stream, kept from the
		// callback thread for the log line disposeBuffers writes.
		std::atomic<double> staleDeviceRate_{0.0};
		std::atomic<bool> processorGone_{false};

		std::vector<Channel> channels_;   // every physical channel, inputs first
		std::vector<ASIOBufferInfo> targetInfos_;   // the opened ones of channels_
		std::vector<LoopbackPair> loopbackPairs_;       // no target or processor channels
		std::vector<HostChannel> loopbackChannels_;     // one per physical output; only the application owns these
		std::vector<double> loopbackSamples_;            // previous loopback block, one plane per output
		std::vector<double> conversion_[directionCount];
		long inputCount_ = 0;
		long outputCount_ = 0;
		long applicationFrames_ = 0;
		long deviceFrames_ = 0;
		bool rateUnavailableLogged_ = false;
		// Fixed for the prepared stream so notifications need no driver query or logging.
		std::atomic<bool> streamResampling_{false};
		double chosenRate_ = 0.0;
		double applicationRate_ = 0.0;
		std::unique_ptr<RateBridge> bridge_;
		struct Planes
		{
			std::vector<double> storage;
			std::vector<double*> pointers;
			void prepare(long channels, long frames);
		};
		Planes applicationPlanes_[directionCount];
		Planes devicePlanes_[directionCount];
		long applicationIndex_ = 0;
		static_assert(std::atomic<uint64_t>::is_always_lock_free, "ASIO positions must be lock-free on every target");
		std::atomic<uint64_t> applicationCalls_{0};
		// The device position at which this run's first device period began.
		// asio.h has the position return to zero at start(), but some drivers
		// carry it on across stop/start, so the origin is taken from the device's
		// own clock at the first valid reading of each run, less the periods
		// that have passed by then.
		std::atomic<uint64_t> deviceOrigin_{0};
		std::atomic<bool> deviceOriginKnown_{false};
		uint64_t devicePeriods_ = 0;   // buffer-switch thread only
		ASIOError targetOutputReady_ = ASE_NotPresent;
		ASIOCallbacks* trampolines_ = nullptr;
		ASIOCallbacks* quarantinedCallbacks_ = nullptr;
		bool quarantineDisposesTarget_ = false;
		bool quarantineClosesProcessor_ = false;
		// True only while createBuffers runs. The host owns its ASIOBufferInfo
		// array and may free it once that call returns: JAsioHost (REW) frees
		// it before it calls disposeBuffers (#658).
		bool hostArrayLive_ = false;
		// True while stop() runs: a device period plays silence and neither
		// the period nor a message calls the application (#658).
		std::atomic<bool> stopping_{false};

		StreamFormat format_;
		uint32_t extraLatencyFrames_ = 0;
		// The configuration delay of each direction as last seen. Seeded on the
		// control thread when the stream is prepared, then owned by the
		// buffer-switch thread.
		uint32_t seenEngineLatency_[directionCount] = {0, 0};
		StreamStats stats_;
	};
}
