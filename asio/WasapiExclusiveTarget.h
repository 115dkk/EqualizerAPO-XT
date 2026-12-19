/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The second kind of target behind the ASIO wrapper
	(docs/architecture/wasapi-exclusive-study.md, section 5): an IASIO that
	opens Windows audio endpoints in WASAPI exclusive mode instead of
	forwarding to a hardware ASIO driver. An application that picks the
	wrapper entry gets what exclusive mode gives it - no engine mixing or
	resampling, the device's own period, the sample rate it asks for - and
	the engine host processes the stream on the way, exactly as for a real
	ASIO target. The wrapper does not know the difference.

	One target holds up to two endpoints of one device: a playback endpoint
	(the ASIO outputs) and a recording endpoint (the ASIO inputs). Both run
	event driven at the ASIO buffer size; when both are present the playback
	stream is the clock and captured packets are queued into the input
	buffers, zero-filled when the recording side has not delivered yet.
	The two endpoints may also belong to two devices on two clocks (#575):
	then the drift follower (asio/DriftFollower.h) keeps the recording side
	on the playback clock.

	Exclusive mode takes integer containers on most hardware, so the sample
	type reported per channel is whatever the endpoint accepted at the
	current rate, tried in a fixed order from the endpoint's own device
	format. The wrapper converts to float at its edge as it does for any
	driver. Nothing here depends on the Common library: the file compiles
	into the wrapper DLL, the probe and the tests alike.

	The pure parts (container order, buffer-size policy, interleaving, the
	bridge calibration, the capture packet timeline, the capture queue, the
	output staging and the judgement of a device that went away) live in the
	wasapi namespace so the tests can pin them without a device; the stream
	thread only calls
	COM and hands them the numbers.
*/

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "asio/AsioSdk.h"
#include "asio/ComObject.h"
#include "asio/DriftFollower.h"
#include "asio/DriverNameText.h"
#include "asio/HostCallbacks.h"
#include "asio/SampleCodec.h"
#include "platform/windows/ComPtr.h"
#include "platform/windows/EndpointId.h"
#include "platform/windows/Win32Resource.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

namespace eapo::asio
{
	namespace wasapi
	{
		// A sample container exclusive mode may accept, with the ASIO type the
		// wrapper sees for it.
		struct Container
		{
			long asioType = 0;          // ASIOSampleType
			unsigned bits = 0;          // container bits
			unsigned validBits = 0;     // valid bits inside the container
			bool isFloat = false;

			unsigned bytes() const noexcept {return bits / 8;}
		};

		// The device calls used from stream setup and the real-time stream
		// thread. The production adapter owns IAudioClient and its render or
		// capture service. Tests provide a cadence-controlled adapter with the
		// same event and buffer contract.
		class IEndpointClient
		{
		public:
			virtual ~IEndpointClient() = default;
			virtual HRESULT isFormatSupported(const WAVEFORMATEX* format) noexcept = 0;
			virtual HRESULT initialize(const WAVEFORMATEX* format, REFERENCE_TIME period, UINT32 expectedFrames,
				UINT32& actualFrames, REFERENCE_TIME& latency) noexcept = 0;
			virtual void close() noexcept = 0;
			virtual HRESULT start() noexcept = 0;
			virtual HRESULT stop() noexcept = 0;
			virtual HANDLE event() const noexcept = 0;
			virtual void prepareClock() noexcept = 0;
			virtual HRESULT getClockPosition(UINT64* frames, UINT64* qpcNanos) noexcept = 0;
			virtual HRESULT getRenderBuffer(UINT32 frames, BYTE** data) noexcept = 0;
			virtual HRESULT releaseRenderBuffer(UINT32 frames, DWORD flags) noexcept = 0;
			virtual HRESULT getNextPacketSize(UINT32* frames) noexcept = 0;
			// qpcPosition (may be null): when the packet's first frame was
			// recorded, in 100 ns units of the performance counter.
			virtual HRESULT getCaptureBuffer(BYTE** data, UINT32* frames, DWORD* flags,
				UINT64* devicePosition, UINT64* qpcPosition) noexcept = 0;
			virtual HRESULT releaseCaptureBuffer(UINT32 frames) noexcept = 0;
		};

		struct EndpointSetup
		{
			std::unique_ptr<IEndpointClient> client;
			std::wstring learningId; // opt in to cross-instance learning in a test
			std::wstring friendlyName;
			std::wstring deviceName;    // the device's own name (PKEY_DeviceInterface_FriendlyName), e.g. "UMIK-2"
			unsigned channels = 0;
			unsigned long channelMask = 0;
			unsigned sampleRate = 0;
			REFERENCE_TIME minPeriodHns = 0;
			REFERENCE_TIME defaultPeriodHns = 0;   // GetDevicePeriod's default; 0: unknown
			Container container;
			GUID containerId = GUID_NULL;   // PKEY_Device_ContainerId: the physical device the endpoint belongs to
		};

		// The containers in the order they are tried at a sample rate: the
		// endpoint's own device format first (that is what the Sound
		// settings show and what an exclusive-mode player would match), then
		// float, 32, 24-in-32, packed 24 and 16 bit. An unknown device
		// format contributes nothing and the fixed list stands.
		std::vector<Container> containerCandidates(const WAVEFORMATEX* deviceFormat, size_t deviceFormatBytes);

		// The WAVEFORMATEXTENSIBLE for a container at a rate and layout.
		WAVEFORMATEXTENSIBLE makeFormat(const Container& container, unsigned channels, unsigned rate, unsigned long channelMask);

		// What getBufferSize answers for an endpoint whose smallest exclusive
		// period is `minPeriodFrames`. Preferred: the first power of two at
		// or above the minimum (never below 32), the smallest buffer the
		// device can take as its own period. Smaller powers of two down to
		// an eighth of that (never below 32) are offered too: the device
		// then runs at the preferred size and each of its periods serves
		// several of the application's buffers (initialBridge). A game's
		// "128" on a device whose minimum is 3 ms opens instead of being
		// refused; the device hears the same blocks, as late, as it would
		// at the preferred size. Up to 2048. Powers of two satisfy every
		// alignment a WaveRT driver has been seen to demand (HDAudio wants
		// multiples of 128).
		struct BufferPolicy
		{
			long minSize = 0;
			long maxSize = 0;
			long preferredSize = 0;
			long granularity = -1;
		};
		BufferPolicy bufferPolicy(unsigned minPeriodFrames);

		// The name an application sees for a channel (#575): the device's own
		// name, the direction and the number ("UMIK-2 In 1"), within the
		// `capacity` bytes of ASIOChannelInfo.name. REW applies a UMIK's
		// calibration when the input's name carries the model. A name that
		// does not fit loses the end of the device part, never the direction
		// or the number; without a device name the channel is "In 1". The
		// device part is printable ASCII (drivername::asciiName): a Cyrillic
		// or Korean adapter name is transliterated.
		void channelName(const std::wstring& deviceName, bool input, long channel, char* out, size_t capacity) noexcept;

		// How many ASIO buffers of `frames` one device period holds when the
		// stream opens: 1 from the preferred size up, otherwise the smallest
		// count that reaches it (a power of two for power-of-two buffers).
		unsigned initialBridge(long frames, long preferredSize) noexcept;

		// The capture queue's size in frames with the drift follower, for a
		// stream rate and a playback device period: eight device periods and
		// at least a tenth of a second.
		size_t followerQueueFrames(unsigned rate, unsigned devicePeriodFrames) noexcept;

		struct CapturePlan
		{
			size_t dropFromQueue = 0;
			size_t copyFrames = 0;
		};
		CapturePlan planCapturePacket(size_t pendingFrames, size_t capacityFrames, size_t packetFrames) noexcept;

		// Frames <-> 100 ns units at a rate, both to nearest, so a period
		// survives the round trip the audio stack puts it through.
		unsigned framesFromHns(long long hns, unsigned rate);
		long long hnsFromFrames(unsigned frames, unsigned rate);

		// Planes of `bytesPerSample` samples <-> one interleaved block.
		void interleave(const void* const* planes, unsigned channels, unsigned bytesPerSample, unsigned frames, void* block);
		void deinterleave(const void* block, unsigned channels, unsigned bytesPerSample, unsigned frames, void* const* planes);

		// The MMDevice id of an endpoint GUID ({...}) in one flow.
		using winutil::endpointId;

		// The bridge calibration (f43d797d, docs/features/asio.md): the
		// spacing of the first events of a stream, their median against the
		// ASIO period, a device period of the smallest multiple that covers
		// it when the median is over one and a half periods, never more than
		// eight. The values are measured; change them here only.
		constexpr unsigned bridgeCalibrationEvents = 12;
		constexpr unsigned bridgeCap = 8;
		constexpr uint64_t bridgeThresholdNumerator = 3;     // 1.5 periods
		constexpr uint64_t bridgeThresholdDenominator = 2;

		// Decides how many ASIO periods one device period holds. Fed the
		// spacing of consecutive device events; decides once, on the last
		// calibration event. The stream opened with `currentBridge` ASIO
		// periods per device period (initialBridge), so the spacing is
		// judged against that device period, and the answer is never below
		// it: a factor above currentBridge asks for a reopen. A forced value
		// (EAPO_WASAPI_FORCE_BRIDGE, read by the caller) above currentBridge
		// and up to the cap decides up front; any other forced value is
		// ignored.
		class BridgeCalibrator
		{
		public:
			BridgeCalibrator(uint64_t periodNanos, unsigned currentBridge, int forcedBridge) noexcept;

			// True on the call that decides; spacings after that are ignored.
			bool addSpacing(uint64_t spacingNanos) noexcept;
			bool decided() const noexcept {return decided_;}
			bool forced() const noexcept {return forced_;}
			unsigned factor() const noexcept {return factor_;}

		private:
			uint64_t periodNanos_ = 0;
			uint64_t spacings_[bridgeCalibrationEvents] = {};
			unsigned count_ = 0;
			unsigned current_ = 1;
			unsigned factor_ = 1;
			bool decided_ = false;
			bool forced_ = false;
		};

		// Adapted from Custom Audio Manager by weirdsoup (MIT); see ThirdPartyNotices.txt.
		// The packet timeline only observes gaps and overlap; callers still
		// decide how to handle each packet's audio.
		class CapturePacketTimeline
		{
		public:
			struct Counts
			{
				uint64_t missingFrames = 0;
				uint64_t repeatedFrames = 0;
				uint64_t discontinuities = 0;
			};

			void reset() noexcept;
			void resetPosition() noexcept;
			void add(uint64_t devicePosition, unsigned frames, DWORD flags) noexcept;
			const Counts& counts() const noexcept {return counts_;}

		private:
			Counts counts_;
			uint64_t nextPosition_ = 0;
			bool positionKnown_ = false;
		};

		// The recording side's frames between the device's packets and the
		// ASIO periods. Holds at most `capacityFrames` (two device periods);
		// older audio makes way so the input never drifts further than that
		// behind the output clock. With the drift follower the capacity is
		// eight device periods: the follower keeps the level, the capacity
		// only bounds it (followerQueueFrames: and at least a tenth of a
		// second). A stream with an input reserve adds twice that reserve
		// to this capacity.
		class CaptureQueue
		{
		public:
			void reset(unsigned channels, unsigned bytesPerSample, size_t capacityFrames);
			bool prepareResampling(long asioType, unsigned periodFrames);
			void clear() noexcept;
			// Forgets every queued frame and keeps the storage: no free, no
			// allocation, for a stream that starts again.
			void discard() noexcept {pendingFrames_ = 0;}

			// One captured packet of interleaved frames; a silent packet
			// (AUDCLNT_BUFFERFLAGS_SILENT) queues zeros and `data` is not read.
			void push(const void* data, size_t frames, bool silent) noexcept;
			// One ASIO period of `frames` into the planes. When fewer frames
			// are queued the planes are zero-filled, the queue is left as it
			// is, an underrun is counted and the answer is false.
			bool take(void* const* planes, unsigned frames) noexcept;
			// One ASIO period with the follower's adjustment (DriftFollower::beforeTake):
			// `hold` frames of zeros first, then `frames - hold` from the queue; `drop`
			// frames are discarded from the head before taking, and `repeat` takes one
			// frame less and repeats the last frame taken at the end of the period. A
			// queue that cannot cover what it must give zero-fills the whole period
			// without consuming, as take() does, counts an underrun and answers false.
			// A drop never uncovers the period: only frames above what the period
			// takes are dropped. A period that is all hold answers true.
			bool take(void* const* planes, unsigned frames, const TakeAdjustment& adjust) noexcept;

			size_t pendingFrames() const noexcept {return pendingFrames_;}
			size_t capacityFrames() const noexcept {return frameBytes_ != 0 ? storage_.size() / frameBytes_ : 0;}
			uint64_t underruns() const noexcept {return underruns_;}
			// Frames push() discarded from the head because the queue was full.
			uint64_t discardedFrames() const noexcept {return discarded_;}

		private:
			bool takeResampled(void* const* planes, unsigned frames, const TakeAdjustment& adjust) noexcept;
			DriftResampler resampler_;
			SampleCodec codec_;
			std::vector<unsigned char> encoded_;
			std::vector<double> decoded_;
			std::vector<double> converted_;
			std::vector<unsigned char> storage_;
			unsigned channels_ = 0;
			unsigned bytesPerSample_ = 0;
			size_t frameBytes_ = 0;
			size_t pendingFrames_ = 0;
			uint64_t underruns_ = 0;
			uint64_t discarded_ = 0;
		};

		// The playback side's ASIO periods gathered into one device period:
		// `bridge` periods, each at its slot of the device block, written to
		// the device in one GetBuffer/ReleaseBuffer once the last is in.
		class OutputStager
		{
		public:
			struct Step
			{
				unsigned slot = 0;          // where this ASIO period goes in the block
				unsigned writeFrames = 0;   // frames to write to the device now; 0 while gathering
			};

			void reset(unsigned bridge, unsigned framesPerPeriod) noexcept;
			Step stage() noexcept;
			unsigned bridge() const noexcept {return bridge_;}
			unsigned staged() const noexcept {return staged_;}

		private:
			unsigned bridge_ = 1;
			unsigned framesPerPeriod_ = 0;
			unsigned staged_ = 0;
		};

		// A device that went away: AUDCLNT_E_DEVICE_INVALIDATED from a
		// GetBuffer or ReleaseBuffer, or this many event waits of
		// `eventWaitMs` in a row without an event.
		constexpr unsigned long eventWaitMs = 500;
		constexpr unsigned deviceLostTimeouts = 4;

		enum class StreamHealth
		{
			Continue,       // an event came; serve on
			Retry,          // the wait timed out; wait again
			DeviceLost,     // end the stream and ask the host for a reset
		};

		class StreamHealthJudge
		{
		public:
			// After each wait: whether it timed out, and the worst HRESULT the
			// device calls of that event returned (S_OK after a timeout). An
			// event resets the timeout count.
			StreamHealth judgeWait(bool timedOut, HRESULT deviceResult) noexcept;
			unsigned consecutiveTimeouts() const noexcept {return timeouts_;}

		private:
			unsigned timeouts_ = 0;
		};
	}

	class WasapiExclusiveTarget final : public ComObject<WasapiExclusiveTarget, IASIO>, public drivername::IAsciiDriverName
	{
	public:
		// Either GUID may be empty; not both. The GUIDs are the endpoint
		// GUIDs the Device Selector knows ({...}), not full MMDevice ids.
		WasapiExclusiveTarget(std::wstring renderEndpointGuid, std::wstring captureEndpointGuid, bool inputReserve = false);
		// Adapter constructor used by deterministic stream-thread tests. An empty
		// setup disables that direction; no MMDevice is opened.
		WasapiExclusiveTarget(wasapi::EndpointSetup render, wasapi::EndpointSetup capture, bool inputReserve = false);
		~WasapiExclusiveTarget();
		WasapiExclusiveTarget(const WasapiExclusiveTarget&) = delete;
		WasapiExclusiveTarget& operator=(const WasapiExclusiveTarget&) = delete;

		// IUnknown
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override;

		// drivername::IAsciiDriverName: the same endpoint name in printable
		// ASCII, what the wrapper reports to the application (#575).
		void asciiDriverName(char* name, size_t capacity) noexcept override;

		// IASIO
		ASIOBool init(void* sysHandle) override;
		// The endpoint's name in the ANSI code page: the wrapper names the
		// stream for the engine with it (Device: lines), so it keeps the form
		// it has always had.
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

		// Observation for the probe: periods delivered, capture packets that
		// were not there in time (zero-filled), render periods the thread
		// could not hand to the device in time.
		struct Counters
		{
			uint64_t periods = 0;
			uint64_t inputUnderruns = 0;
			uint64_t captureQueueFrames = 0;   // how many recorded frames the queue can hold
			uint64_t captureMissingFrames = 0;
			uint64_t captureRepeatedFrames = 0;
			uint64_t captureDiscontinuities = 0;
			uint64_t outputMisses = 0;
			// Events that came more than 1.75 periods after the previous one:
			// a driver that signals at its own period rather than the one it
			// accepted, which leaves the gap unplayed at this buffer size.
			uint64_t slowEvents = 0;
			// The interval between consecutive events, averaged and at its
			// worst, in microseconds; what a driver's period really is.
			uint64_t eventIntervalAvgUs = 0;
			uint64_t eventIntervalMaxUs = 0;
			// How long servePeriod (the whole callback chain) took, at its worst.
			uint64_t serviceMaxUs = 0;
			// The device period in ASIO periods the stream settled on.
			uint64_t bridge = 1;
			// Two devices (#575): whether the drift follower ran, the level it
			// kept, and the frames it dropped and repeated.
			bool follower = false;
			bool followerSettled = false;   // the pre-roll and the settling second are over
			// Every frame of silence the follower answered with hold, the
			// pre-roll included: a recording endpoint that delivers nothing
			// keeps the follower in its pre-roll, the input silent and this
			// count growing, without an input underrun.
			uint64_t followerHeldFrames = 0;
			uint64_t followerTargetFrames = 0;
			uint64_t followerSettledLevel = 0;   // the mean level of the settling second, in frames; 0 until settled
			uint64_t followerArrivalFrames = 0;  // the largest arrival the follower reckons with
			uint64_t followerLateFrames = 0;     // how far a playback event came off its period
			uint64_t driftDroppedFrames = 0;
			uint64_t driftRepeatedFrames = 0;
		};
		Counters counters() const noexcept;

	private:
		// One endpoint in one direction, from the device to the running stream.
		struct Port
		{
			bool capture = false;
			std::wstring endpointGuid;
			std::wstring friendlyName;
			std::wstring deviceName;                    // PKEY_DeviceInterface_FriendlyName; names the channels
			winutil::ComPtr<IMMDevice> device;
			std::unique_ptr<wasapi::IEndpointClient> endpoint;
			std::vector<unsigned char> deviceFormat;   // WAVEFORMATEX blob, PKEY_AudioEngine_DeviceFormat
			unsigned channels = 0;
			unsigned long channelMask = 0;
			unsigned deviceRate = 0;
			REFERENCE_TIME minPeriodHns = 0;            // from GetDevicePeriod, independent of sample rate
			REFERENCE_TIME defaultPeriodHns = 0;        // GetDevicePeriod's default; 0: unknown
			UINT32 streamFrames = 0;                    // the buffer the stream opened with
			GUID containerId = GUID_NULL;               // PKEY_Device_ContainerId; GUID_NULL when unknown
			wasapi::Container container;                // negotiated for the current rate
			bool haveContainer = false;
			std::vector<std::vector<unsigned char>> planes[2];   // [half][channel], the ASIO buffers; live from createBuffers to disposeBuffers
			std::vector<void*> planePointers[2];         // [half][channel], stable aliases into planes
			std::vector<unsigned char> block;           // one interleaved device period (bridge ASIO periods)
			wasapi::CapturePacketTimeline captureTimeline; // capture: device packet positions and diagnostic totals
			wasapi::CaptureQueue queue;                 // capture: packets not yet handed out
			std::atomic<long> latencyFrames{0};
			// The device period in ASIO periods. 1 on a driver that honours
			// the period it accepted; a driver that signals at its own coarser
			// cycle gets a device period of `bridge` ASIO periods and the host
			// is called that many times per event, gap-free (see streamThread).
			unsigned bridge = 1;
			wasapi::OutputStager stager;                // output: ASIO periods interleaved into block so far

			void closeStream() noexcept;
			void releasePlanes() noexcept;
			void closeDevice() noexcept;
		};

		bool openPort(Port& port, IMMDeviceEnumerator* enumerator, char* message);
		bool negotiate(Port& port, unsigned rate, wasapi::Container* found) const;
		bool twoClocks() const noexcept;
		bool acceptsRate(Port& port, unsigned rate, wasapi::Container* found) const;
		bool choosePairRate();
		HRESULT initializeStream(Port& port, long frames, unsigned bridge);
		HRESULT initializeAtOwnPeriod(Port& port, const WAVEFORMATEX* format, UINT32& bufferFrames, REFERENCE_TIME& latency);
		bool prepareStreams(long frames, unsigned bridge, char* message);
		bool rebridge(unsigned factor) noexcept;
		void primeOutput() noexcept;
		bool startEndpoints() noexcept;
		void noteDeviceResult(HRESULT hr) noexcept;
		void streamThread() noexcept;
		void servePeriod(long half) noexcept;
		void commitOutput(long half) noexcept;
		void drainCapture(Port& port) noexcept;
		unsigned inputReserveFrames() const noexcept;
		void resetFollower(long frames, long deviceFrames, unsigned packetFrames) noexcept;
		void closeFollowerRun(const Counters& atStart, const wasapi::CapturePacketTimeline::Counts& captureAtStart, uint64_t discardedAtStart) noexcept;
		void setError(const char* message) noexcept;
		void fillTimeInfo(ASIOTime& time) const noexcept;

		Port ports_[2];                   // [0] playback (outputs), [1] recording (inputs)
		bool injectedEndpoints_ = false;
		// Two devices (#575): set by init when both endpoints are present and
		// do not share a clock. The follower is the stream thread's, apart
		// from createBuffers, which runs while no stream thread does.
		bool followerMode_ = false;
		const bool inputReserve_;
		wasapi::DriftFollower follower_;
		// The largest arrival and the latest event a settled follower saw, and
		// the stream it saw them on: the next start of that stream begins with it.
		wasapi::DriftFollower::Start learnedStart_;
		unsigned learnedRate_ = 0;
		long learnedDeviceFrames_ = 0;
		unsigned learnedPacketFrames_ = 0;
		long followerDeviceFrames_ = 0;       // the stream the follower was last reset for
		unsigned followerPacketFrames_ = 0;
		std::atomic<long> followerTarget_{0};   // follower_.targetFrames() for getLatencies on the host's thread
		std::atomic<long> resamplerDelay_{0};  // published separately when timed pre-roll gives up
		unsigned outputLead_ = 0;
		uint64_t submittedFrames_ = 0;          // render clock position of the next block, including the silent prime
		uint64_t eventNanos_ = 0;               // stream thread: when the current playback event came
		bool initialized_ = false;
		bool prepared_ = false;
		std::atomic<bool> running_{false};
		std::atomic<bool> stopRequested_{false};
		std::atomic<bool> threadAlive_{false};
		std::atomic<unsigned long> threadId_{0};
		std::atomic<unsigned> bridge_{1};
		std::thread thread_;
		winutil::UniqueHandle stopEvent_;
		winutil::UniqueHandle startAckEvent_;
		std::atomic<long> startResult_{ASE_OK};
		HostCallbacks host_;
		long frames_ = 0;
		unsigned rate_ = 0;
		std::atomic<long> pendingHalf_{-1};  // the half whose output has not been committed yet
		std::atomic<bool> committed_{false};
		HRESULT deviceResult_ = S_OK;        // stream thread: the worst device call result of the current event
		std::atomic<uint64_t> samplePosition_{0};
		Counters counters_;  // Stream thread writes; readers observe only after stop() joins.
		char errorMessage_[errorMessageBytes] = {};
	};
}
