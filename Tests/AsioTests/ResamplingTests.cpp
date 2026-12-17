/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

#include "asio/AsioWrapper.h"
#include "asio/ChosenRates.h"
#include "asio/Clock.h"
#include "asio/DaemonProcessor.h"
#include "asio/InProcProcessor.h"
#include "asio/ThreadHostLink.h"
#include "Tests/AsioSupport/HostStub.h"
#include "Tests/AsioTests/FakeEndpointClient.h"
#include "Tests/FakeAsioDriver/FakeAsio.h"
#include "Tests/FakeRegistry.h"
#include "Tests/TestDirectory.h"
#include "../TestHarness.h"

namespace
{
	using namespace eapo::asio;
	test::HarnessAccess harness;
	constexpr GUID wrapperId = {0xc0ffee09, 0x1111, 0x4222, {0x83,0x33,0x44,0x44,0x55,0x55,0x66,0x66}};
	constexpr double pi = 3.14159265358979323846;

	struct Rig
	{
		FakeAsioDriver* fake;
		AsioWrapper* wrapper;
		asiotest::HostStub host;
		Rig(FakeAsioConfig config, StreamOptions options, asiotest::HostStub::Options hostOptions,
			std::unique_ptr<IStreamProcessor> processor = std::make_unique<PassthroughProcessor>(),
			ApplicationRates* rates = nullptr, const GUID& entry = wrapperId)
			: fake(new FakeAsioDriver()), wrapper(nullptr), host(hostOptions)
		{
			fake->configure(&config);
			wrapper = new AsioWrapper(fake, entry, CLSID_FakeAsioText, options, std::move(processor), nullptr, rates);
			fake->Release();
			host.openChannels(config.inputChannels, config.outputChannels);
			harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "fake wrapper initializes");
		}
		~Rig()
		{
			if (wrapper->state() == AsioWrapper::State::Running)
				wrapper->stop();
			if (wrapper->state() == AsioWrapper::State::Prepared)
				wrapper->disposeBuffers();
			wrapper->Release();
		}
		Rig(const Rig&) = delete;
		Rig& operator=(const Rig&) = delete;
		void open(long frames, double rate = 44100)
		{
			harness.requireEqual(wrapper->setSampleRate(rate), ASE_OK, "application selects its rate");
			harness.requireEqual(host.createBuffers(wrapper, frames), ASE_OK, "buffers open");
			harness.requireEqual(wrapper->start(), ASE_OK, "stream starts");
		}
	};

	FakeAsioConfig configFor(double rate = 48000)
	{
		FakeAsioConfig config;
		config.sampleRate = rate;
		config.maxSize = 16384;
		config.inputChannels = 1;
		config.outputChannels = 1;
		return config;
	}

	StreamOptions resamplingOptions()
	{
		StreamOptions options;
		options.allowResampling = true;
		options.mode = Mode::Sync;
		return options;
	}

	std::vector<double> decode(const unsigned char* bytes, size_t size, long type = ASIOSTInt32LSB)
	{
		SampleCodec codec;
		findSampleCodec(type, codec);
		std::vector<double> result(size / codec.bytesPerSample);
		codec.toDouble(bytes, result.data(), static_cast<unsigned>(result.size()));
		return result;
	}

	std::vector<double> captured(Rig& rig, bool input = false)
	{
		const unsigned char* bytes = nullptr;
		unsigned long size = 0;
		if (input)
			rig.fake->suppliedInput(0, &bytes, &size);
		else
			rig.fake->capturedOutput(0, &bytes, &size);
		return decode(bytes, size);
	}

	bool allZero(const std::vector<double>& signal, size_t first = 0)
	{
		return first < signal.size() && std::all_of(signal.begin() + first, signal.end(), [](double sample) {return sample == 0.0;});
	}

	size_t peak(const std::vector<double>& signal)
	{
		size_t result = 0;
		for (size_t frame = 1; frame < signal.size(); frame++)
		{
			if (std::abs(signal[frame]) > std::abs(signal[result]))
				result = frame;
		}
		return result;
	}

	void checkTone(const std::vector<double>& signal, double expectedGain, double rate = 48000)
	{
		const size_t first = static_cast<size_t>(rate / 10.0);
		harness.require(signal.size() >= static_cast<size_t>(rate * 2.0), "at least two seconds reach the device");
		double ss = 0.0, cc = 0.0, sc = 0.0, ys = 0.0, yc = 0.0;
		for (size_t frame = first; frame < signal.size(); frame++)
		{
			const double angle = 2.0 * pi * 1000.0 * static_cast<double>(frame) / rate;
			const double sine = std::sin(angle), cosine = std::cos(angle);
			ss += sine * sine;
			cc += cosine * cosine;
			sc += sine * cosine;
			ys += signal[frame] * sine;
			yc += signal[frame] * cosine;
		}
		const double determinant = ss * cc - sc * sc;
		if (determinant <= 0.0 || signal.size() <= first)
		{
			harness.expect(false, "tone fit has a nondegenerate measurement interval");
			return;
		}
		const double a = (ys * cc - yc * sc) / determinant;
		const double b = (yc * ss - ys * sc) / determinant;
		double residual = 0.0;
		for (size_t frame = first; frame < signal.size(); frame++)
		{
			const double angle = 2.0 * pi * 1000.0 * static_cast<double>(frame) / rate;
			const double error = signal[frame] - a * std::sin(angle) - b * std::cos(angle);
			residual += error * error;
		}
		// The host stub generates float samples, and the target quantizes to
		// signed 32-bit PCM. This permits both roundings, not a frequency error.
		harness.expectNear(std::hypot(a, b), 0.25 * expectedGain, 2e-7, "1 kHz retains its level through conversion and processing");
		harness.expect(std::sqrt(residual / static_cast<double>(signal.size() - first)) < 2e-7,
			"device signal fits 1 kHz within host-float and PCM rounding");
	}

	// Observe the IASIO setter without changing the injected endpoint's behaviour.
	class ObservedTarget final : public ComObject<ObservedTarget, IASIO>
	{
	public:
		explicit ObservedTarget(IASIO* target)
		{
			target->AddRef();
			*target_.put() = target;
		}
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override
		{
			if (object == nullptr)
				return E_POINTER;
			*object = nullptr;
			if (iid != IID_IUnknown)
				return E_NOINTERFACE;
			*object = static_cast<IASIO*>(this);
			AddRef();
			return S_OK;
		}
		ASIOBool init(void* handle) override {return target_->init(handle);}
		void getDriverName(char* name) override {target_->getDriverName(name);}
		long getDriverVersion() override {return target_->getDriverVersion();}
		void getErrorMessage(char* message) override {target_->getErrorMessage(message);}
		ASIOError start() override {return target_->start();}
		ASIOError stop() override {return target_->stop();}
		ASIOError getChannels(long* inputs, long* outputs) override {return target_->getChannels(inputs, outputs);}
		ASIOError getLatencies(long* input, long* output) override {return target_->getLatencies(input, output);}
		ASIOError getBufferSize(long* minimum, long* maximum, long* preferred, long* granularity) override
			{return target_->getBufferSize(minimum, maximum, preferred, granularity);}
		ASIOError canSampleRate(ASIOSampleRate rate) override {return target_->canSampleRate(rate);}
		ASIOError getSampleRate(ASIOSampleRate* rate) override
		{
			if (scriptRates)
			{
				if (rate == nullptr)
					return ASE_InvalidParameter;
				*rate = rateReads++ == 0 ? firstRate : secondRate;
				return ASE_OK;
			}
			return target_->getSampleRate(rate);
		}
		ASIOError setSampleRate(ASIOSampleRate rate) override
		{
			setSampleRateCalls++;
			return target_->setSampleRate(rate);
		}
		ASIOError getClockSources(ASIOClockSource* clocks, long* count) override {return target_->getClockSources(clocks, count);}
		ASIOError setClockSource(long reference) override {return target_->setClockSource(reference);}
		ASIOError getSamplePosition(ASIOSamples* position, ASIOTimeStamp* time) override {return target_->getSamplePosition(position, time);}
		ASIOError getChannelInfo(ASIOChannelInfo* info) override {return target_->getChannelInfo(info);}
		ASIOError createBuffers(ASIOBufferInfo* infos, long count, long frames, ASIOCallbacks* callbacks) override
			{return target_->createBuffers(infos, count, frames, callbacks);}
		ASIOError disposeBuffers() override {return target_->disposeBuffers();}
		ASIOError controlPanel() override {return target_->controlPanel();}
		ASIOError future(long selector, void* option) override {return target_->future(selector, option);}
		ASIOError outputReady() override {return target_->outputReady();}
		unsigned setSampleRateCalls = 0;
		bool scriptRates = false;
		double firstRate = 96000.0;
		double secondRate = 48000.0;
		unsigned rateReads = 0;
	private:
		winutil::ComPtr<IASIO> target_;
	};

	class ObservedLink final : public IHostLink
	{
	public:
		std::unique_ptr<eapo::ipc::RingProducer> open(const StreamFormat& format, const StreamOptions& options, OpenReport& report) override
		{
			auto producer = link_.open(format, options, report);
			observed = producer.get();
			return producer;
		}
		void close(std::unique_ptr<eapo::ipc::RingProducer> producer) noexcept override
		{
			observed = nullptr;
			link_.close(std::move(producer));
		}
		eapo::ipc::RingProducer* observed = nullptr;
	private:
		ThreadHostLink link_;
	};

	template<typename Position>
	uint64_t joined(const Position& value)
	{
		return (static_cast<uint64_t>(value.hi) << 32) | value.lo;
	}

	class MutatingProcessor final : public IStreamProcessor
	{
	public:
		explicit MutatingProcessor(Outcome result, bool overwrite = false) : result_(result), overwrite_(overwrite) {}
		OpenReport open(const StreamFormat& format, const StreamOptions&) override
		{
			for (unsigned slot = 0; slot < directionCount; slot++)
			{
				samples_[slot].assign(format.frames, 0.0);
				planes_[slot] = samples_[slot].data();
			}
			OpenReport report;
			report.status = OpenReport::Status::Ok;
			return report;
		}
		double** planes(Direction direction) noexcept override {return &planes_[slotOf(direction)];}
		Outcome process(Direction direction) noexcept override
		{
			calls++;
			for (double& sample : samples_[slotOf(direction)])
				sample = overwrite_ ? 0.25 : sample * 0.25;
			return result_;
		}
		void close() noexcept override {}
		unsigned calls = 0;
	private:
		Outcome result_;
		bool overwrite_;
		std::vector<double> samples_[directionCount];
		double* planes_[directionCount] = {};
	};

	struct ClockCheck
	{
		AsioWrapper* wrapper = nullptr;
		uint64_t calls = 0;
		uint64_t previousTime = 0;
		long frames = 0;
		bool correct = true;
		IASIO* device = nullptr;      // the target, to read its own clock in the callback
		uint64_t earliestTime = 0;    // QPC before starting the endpoint run
	};
	ClockCheck clockCheck;

	void inspectClock(asiotest::HostStub& host, long index)
	{
		ASIOSamples position = {};
		ASIOTimeStamp time = {};
		clockCheck.correct = clockCheck.correct && clockCheck.wrapper->getSamplePosition(&position, &time) == ASE_OK;
		const ASIOTime& forwarded = host.lastTimeInfo();
		const uint64_t expectedPosition = clockCheck.calls * static_cast<uint64_t>(clockCheck.frames);
		clockCheck.correct = clockCheck.correct && joined(position) == expectedPosition
			&& joined(forwarded.timeInfo.samplePosition) == expectedPosition && index == static_cast<long>(clockCheck.calls & 1u)
			&& std::abs(static_cast<double>(joined(time)) - static_cast<double>(joined(forwarded.timeInfo.systemTime))) < 2.0
			&& forwarded.timeInfo.sampleRate == 44100 && forwarded.timeCode.flags == 0;
		if (clockCheck.calls == 0 && clockCheck.device != nullptr)
		{
			// The first call of a run plays the run's first device block: its
			// time stamp is the device's own for that block, whatever position
			// the device carried over from an earlier run.
			ASIOSamples devicePosition = {};
			ASIOTimeStamp deviceTime = {};
			clockCheck.correct = clockCheck.correct
				&& clockCheck.device->getSamplePosition(&devicePosition, &deviceTime) == ASE_OK
				&& std::abs(static_cast<double>(joined(time)) - static_cast<double>(joined(deviceTime))) < 2.0;
		}
		if (clockCheck.calls > 0)
		{
			const double interval = static_cast<double>(joined(time)) - static_cast<double>(clockCheck.previousTime);
			clockCheck.correct = clockCheck.correct && std::abs(interval - clockCheck.frames * 1e9 / 44100.0) <= 1001.0;
		}
		clockCheck.previousTime = joined(time);
		clockCheck.calls++;
	}

	void inspectEndpointClock(asiotest::HostStub& host, long index)
	{
		ASIOSamples position = {};
		ASIOTimeStamp time = {};
		const ASIOTime& forwarded = host.lastTimeInfo();
		const uint64_t expectedPosition = clockCheck.calls * static_cast<uint64_t>(clockCheck.frames);
		clockCheck.correct = clockCheck.correct
			&& clockCheck.wrapper->getSamplePosition(&position, &time) == ASE_OK
			&& joined(position) == expectedPosition
			&& joined(forwarded.timeInfo.samplePosition) == expectedPosition
			&& index == static_cast<long>(clockCheck.calls & 1u)
			&& forwarded.timeInfo.sampleRate == 44100;
		if (clockCheck.calls == 0)
		{
			ASIOSamples devicePosition = {};
			ASIOTimeStamp deviceTime = {};
			// Unlike the deterministic fake driver, the endpoint reads QPC on each
			// call. The first application's timestamp must belong to this run,
			// without depending on how long the OS took to schedule the callback.
			clockCheck.correct = clockCheck.correct
				&& clockCheck.device->getSamplePosition(&devicePosition, &deviceTime) == ASE_OK
				&& joined(devicePosition) == 0
				&& joined(time) >= clockCheck.earliestTime
				&& joined(forwarded.timeInfo.systemTime) >= clockCheck.earliestTime;
		}
		clockCheck.calls++;
	}

	uint64_t impulsePosition = 0;
	long impulseFrames = 0;
	void outputImpulse(asiotest::HostStub& host, long index)
	{
		for (const ASIOBufferInfo& info : host.infos())
		{
			if (info.isInput == ASIOFalse)
			{
				auto* samples = static_cast<int32_t*>(info.buffers[index]);
				for (long frame = 0; frame < impulseFrames; frame++)
					samples[frame] = impulsePosition + static_cast<uint64_t>(frame) == 10000 ? 1073741824 : 0;
			}
		}
		impulsePosition += static_cast<uint64_t>(impulseFrames);
	}
}

TEST_CASE(ResamplingTests, testBufferCreationExplainsWhyTheNewDeviceRateCannotBeConverted)
{
	Rig rig(configFor(), resamplingOptions(), {});
	harness.requireEqual(rig.wrapper->setSampleRate(48000), ASE_OK, "the application selects 48 kHz");
	rig.fake->changeSampleRateSilently(48001);
	harness.expectEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_NoClock, "the new rate pair cannot be converted");
	char message[errorMessageBytes] = {};
	rig.wrapper->getErrorMessage(message);
	harness.expectEqual(std::string(message), std::string("EQ APO XT cannot convert between the application and device sample rates"),
		"the application can retrieve the reason buffers were refused");
}

TEST_CASE(ResamplingTests, testResamplingNegotiationAndInputReference)
{
	Rig rig(configFor(), resamplingOptions(), {});
	double rate = 0.0;
	rig.fake->getSampleRate(&rate);
	harness.expectEqual(rate, 48000.0, "init leaves the device clock alone");
	harness.expectEqual(rig.wrapper->getSampleRate(&rate), ASE_OK, "unselected application rate is available");
	harness.expectEqual(rate, 48000.0, "before selection the application sees the current device rate");
	harness.expectEqual(rig.wrapper->getSampleRate(nullptr), ASE_InvalidParameter, "a null sample rate is refused");
	harness.expectEqual(rig.wrapper->canSampleRate(44100), ASE_OK, "converted rate is accepted");
	harness.expectEqual(rig.wrapper->canSampleRate(48001), ASE_NoClock, "unsupported conversion is refused");
	harness.expectEqual(rig.wrapper->setSampleRate(48001), ASE_NoClock, "an unsupported conversion cannot be selected");
	rig.open(64);
	rig.wrapper->getSampleRate(&rate);
	harness.expectEqual(rate, 44100.0, "application sees its selected rate");
	rig.fake->getSampleRate(&rate);
	harness.expectEqual(rate, 48000.0, "target stays at its initial rate");
	harness.expectEqual(rig.wrapper->format().sampleRate, 48000.0, "engine format is device rate");
	harness.expectEqual(rig.wrapper->format().frames, 64u, "engine format is device frames");
	harness.expectEqual(rig.host.rateChanges(), 0ul, "device rate is not reported as an application rate change");
	FakeAsioCounters counters;
	rig.fake->counters(&counters);
	harness.expectEqual(counters.setSampleRateCalls, 0ul, "resampling never calls the target rate setter");
	rig.fake->pump(300);
	rig.wrapper->stop();
	const std::vector<double> supplied = captured(rig, true);
	RateConverter converter;
	converter.prepare(1, 48000, 44100, static_cast<uint32_t>(supplied.size()));
	std::vector<double> reference(converter.outputFramesFor(static_cast<uint32_t>(supplied.size())));
	const double* source[] = {supplied.data()};
	double* destination[] = {reference.data()};
	converter.process(source, static_cast<uint32_t>(supplied.size()), destination);
	const auto& bytes = rig.host.inputRecord(0);
	const std::vector<double> received = decode(bytes.data(), bytes.size());
	bool exact = received.size() > 66;
	for (size_t frame = 0; frame < received.size(); frame++)
	{
		const double expected = frame < 66 ? 0.0 : reference[frame - 66];
		exact = exact && std::abs(received[frame] - expected) < 1e-9;
	}
	harness.expect(exact, "input matches an independent converter with 66 initial silent frames");
}

TEST_CASE(ResamplingTests, testTonePassthroughEngineAndDaemonModes)
{
	test::TestDirectory directory(L"ResamplingTests");
	const std::wstring path = directory.trackFile(L"config.txt");
	{
		std::ofstream config(path);
		config << "Preamp: -6 dB\n";
	}
	for (unsigned adapter = 0; adapter < 4; adapter++)
	{
		StreamOptions options = resamplingOptions();
		options.configPath = path;
		// This test compares the tone and the reported latency, not timing:
		// the automatic deadline is what the probe gate measures, and a loaded
		// runner (AddressSanitizer in particular) missed 250 ms on the first
		// daemon blocks of this test (#557, #559).
		options.deadlineUs = 20000000;
		options.mode = adapter == 3 ? Mode::Pipelined : Mode::Sync;
		ObservedLink* observed = nullptr;
		std::unique_ptr<IStreamProcessor> processor;
		if (adapter == 0)
			processor = std::make_unique<PassthroughProcessor>();
		else if (adapter == 1)
			processor = std::make_unique<InProcProcessor>();
		else
		{
			auto link = std::make_unique<ObservedLink>();
			observed = link.get();
			processor = std::make_unique<DaemonProcessor>(std::move(link));
		}
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleRate = 44100;
		hostOptions.sineHz = 1000;
		hostOptions.outputScale = 0.25f;
		hostOptions.callOutputReady = adapter % 2 == 1;
		Rig rig(configFor(), options, hostOptions, std::move(processor));
		rig.open(512);
		for (uint32_t sequence = 1; sequence <= 200; sequence++)
		{
			rig.fake->pump(1);
			if (observed != nullptr)
			{
				const ULONGLONG deadline = GetTickCount64() + 10000;
				while ((!observed->observed->completed(Direction::Output, sequence) || !observed->observed->completed(Direction::Input, sequence))
					&& GetTickCount64() < deadline)
					Sleep(1);
				harness.require(observed->observed->completed(Direction::Output, sequence), "daemon completed before the next fake device period");
			}
		}
		rig.wrapper->stop();
		checkTone(captured(rig), adapter == 0 ? 1.0 : std::pow(10.0, -6.0 / 20.0));
		harness.expectEqual(rig.wrapper->stats().late[0] + rig.wrapper->stats().late[1], uint64_t(0), "no processor block is late at a 20 s deadline");
		long inputLatency = 0, outputLatency = 0;
		rig.wrapper->getLatencies(&inputLatency, &outputLatency);
		RateBridge bridge;
		bridge.prepare(44100, 48000, 512, 512, {true}, {true});
		const long targetShare = static_cast<long>(std::ceil((adapter == 3 ? 1024.0 : 512.0) * 44100.0 / 48000.0));
		harness.expectEqual(outputLatency, targetShare + static_cast<long>(bridge.outputLatencyFrames()), "daemon latency is converted from device frames");
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.outputReadyCalls, hostOptions.callOutputReady ? 201ul : 1ul, "outputReady is queried once and signalled only after complete device output");
	}
	directory.removeAll();
}

TEST_CASE(ResamplingTests, testApplicationClockAndRestart)
{
	for (const long keepPosition : {0L, 1L})
	for (const long frames : {64L,512L,-64L,-512L})
	{
		FakeAsioConfig config = configFor();
		// A target that carries its position on across stop/start must not
		// shift the restarted run's time stamps.
		config.keepPositionOnStart = keepPosition;
		const long appFrames = std::abs(frames);
		if (frames < 0)
		{
			config.granularity = 0;
			config.preferredSize = appFrames * 2;
		}
		Rig rig(config, resamplingOptions(), {});
		rig.open(appFrames);
		rig.host.onSwitch = &inspectClock;
		for (unsigned run = 0; run < 2; run++)
		{
			clockCheck = {rig.wrapper, 0, 0, appFrames, true, rig.fake};
			ASIOSamples position = {};
			ASIOTimeStamp stamp = {};
			rig.wrapper->getSamplePosition(&position, &stamp);
			harness.expectEqual(joined(position), uint64_t(0), "start resets application position");
			rig.fake->pump(300);
			harness.expect(clockCheck.correct && clockCheck.calls > 200, "all callback positions, timestamps and indices match the application clock");
			rig.wrapper->stop();
			if (run == 0)
				rig.wrapper->start();
		}
	}
}

TEST_CASE(ResamplingTests, testMeasuredLatencies)
{
	for (const long frames : {64L,512L,2048L})
	{
		FakeAsioConfig config = configFor();
		config.inputImpulseFrame = 10000;
		Rig rig(config, resamplingOptions(), {});
		rig.open(frames);
		impulsePosition = 0;
		impulseFrames = frames;
		rig.host.onSwitch = &outputImpulse;
		long inputLatency = 0, outputLatency = 0;
		rig.wrapper->getLatencies(&inputLatency, &outputLatency);
		const uint32_t deviceFrames = rig.wrapper->format().frames;
		rig.fake->pump(static_cast<long>(50000u / deviceFrames));
		rig.wrapper->stop();
		const auto& inputBytes = rig.host.inputRecord(0);
		const double measuredInput = static_cast<double>(peak(decode(inputBytes.data(), inputBytes.size()))) - 10000.0 * 44100.0 / 48000.0;
		const double measuredOutput = static_cast<double>(peak(captured(rig))) * 44100.0 / 48000.0 - 10000.0;
		harness.expect(measuredInput <= inputLatency && measuredOutput <= outputLatency, "reported latencies never understate the measured impulse delay");
		// The fake records at the callback and reports one device buffer of its
		// own latency, which the impulse does not see. Less that share, the
		// figures match the measurement to the frame it is read on.
		const long targetShare = static_cast<long>(std::ceil(deviceFrames * 44100.0 / 48000.0));
		harness.expect(inputLatency - targetShare - measuredInput <= 2.0
			&& outputLatency - targetShare - measuredOutput <= 2.0,
			"reported latencies do not overstate the measured impulse delay");
		std::printf("Resampling 44100/48000 app=%ld device=%u: reported input=%ld (%.6f ms) output=%ld (%.6f ms); measured input=%.6f (%.6f ms) output=%.6f (%.6f ms)\n",
			frames, deviceFrames, inputLatency, inputLatency * 1000.0 / 44100, outputLatency, outputLatency * 1000.0 / 44100,
			measuredInput, measuredInput * 1000.0 / 44100, measuredOutput, measuredOutput * 1000.0 / 44100);
	}
}

TEST_CASE(ResamplingTests, testEqualRates)
{
	std::vector<double> ordinary;
	for (unsigned run = 0; run < 2; run++)
	{
		const FakeAsioConfig config = configFor();
		StreamOptions options;
		options.allowResampling = run != 0;
		Rig rig(config, options, {});
		rig.open(64, 48000);
		rig.fake->pump(40);
		rig.wrapper->stop();
		const auto result = captured(rig);
		if (run == 0)
			ordinary = result;
		else
			harness.expect(result.size() == ordinary.size() && std::memcmp(result.data(), ordinary.data(), result.size() * sizeof(double)) == 0,
				"equal rates leave target PCM bit-identical with resampling on or off");
	}
}

TEST_CASE(ResamplingTests, testRateChangesAndDeviceSizing)
{
	{
		Rig rig(configFor(), resamplingOptions(), {}, std::make_unique<PassthroughProcessor>());
		rig.open(64);
		rig.fake->pump(10);
		harness.expectEqual(rig.wrapper->setSampleRate(96000), ASE_OK, "live application rate changes are accepted for the next stream");
		harness.expectEqual(rig.host.lastRateChange(), 96000.0, "application sees its requested new rate");
		harness.expectEqual(rig.host.resetRequests(), 1ul, "application rate change requests reset");
		harness.expectEqual(rig.wrapper->setSampleRate(96000), ASE_OK, "the pending application rate can be selected again");
		harness.expectEqual(rig.host.resetRequests(), 1ul, "repeating the pending rate does not request another reset");
		double rate = 0;
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, 44100.0, "existing buffers retain their original application rate until reopened");
		rig.fake->pump(10);
		rig.wrapper->disposeBuffers();
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_OK, "new rate stream reopens");
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, 96000.0, "reopened stream adopts new application rate");
		rig.wrapper->start();
		rig.fake->pump(10);
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.setSampleRateCalls, 0ul, "application changes never set the device rate");
	}
	for (const long frames : {64L,2048L})
	{
		Rig rig(configFor(192000), resamplingOptions(), {});
		rig.open(frames);
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.lastBufferSize, frames == 64 ? 256L : 8192L, "target receives nearest-ratio power-of-two buffer");
	}
}

// Adobe Audition (#575) creates its buffers at the rate the driver reports,
// asks for the document's rate only then, and on the reset the wrapper asks
// for it releases the driver and creates a new one. The new wrapper has to
// report the rate the application chose, as a hardware driver's clock does,
// or the application asks again, twice, and gives up. The device numbers are
// the reporter's: 96 kHz, buffers of 64 to 2048 frames, 2048 frames asked for.
TEST_CASE(ResamplingTests, testChosenRateCarriesToTheNextDriver)
{
	for (const double documentRate : {44100.0, 48000.0})
	{
		FakeAsioConfig config = configFor(96000);
		config.minSize = 64;
		config.maxSize = 2048;
		config.preferredSize = 512;
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleRate = documentRate;
		hostOptions.sineHz = 1000;
		hostOptions.outputScale = 0.25f;
		ApplicationRates rates;
		{
			Rig rig(config, resamplingOptions(), hostOptions, std::make_unique<PassthroughProcessor>(), &rates);
			harness.requireEqual(rig.host.createBuffers(rig.wrapper, 2048), ASE_OK, "buffers open at the rate the driver reports");
			double rate = 0.0;
			rig.wrapper->getSampleRate(&rate);
			harness.expectEqual(rate, 96000.0, "a fresh entry reports the device rate");
			harness.expectEqual(rig.wrapper->setSampleRate(documentRate), ASE_OK, "the document's rate is accepted");
			harness.expectEqual(rig.host.resetRequests(), 1ul, "the application is asked to reset");
		}
		Rig rig(config, resamplingOptions(), hostOptions, std::make_unique<PassthroughProcessor>(), &rates);
		double rate = 0.0;
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, documentRate, "the next driver reports the rate the application chose");
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 2048), ASE_OK, "buffers open at the chosen rate");
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, documentRate, "the stream runs at the chosen rate");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "the stream starts");
		rig.fake->pump(120);
		rig.wrapper->stop();
		checkTone(captured(rig), 1.0, 96000);
		harness.expectEqual(rig.host.resetRequests(), 0ul, "the reopened stream asks for no further reset");
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.setSampleRateCalls, 0ul, "the device keeps its own rate");
		harness.expectEqual(counters.lastBufferSize, 2048L, "the device buffer is the largest the device offers");
	}
}

// The carried rate belongs to its entry, and only an entry that resamples to
// it follows it; anything else opens at the device rate.
TEST_CASE(ResamplingTests, testCarriedRateNeedsTheEntryAndAConversion)
{
	constexpr GUID otherEntry = {0xc0ffee0a, 0x1111, 0x4222, {0x83,0x33,0x44,0x44,0x55,0x55,0x66,0x66}};
	ApplicationRates rates;
	rates.remember(wrapperId, 44100, 96000);
	double rate = 0.0;
	{
		Rig rig(configFor(96000), resamplingOptions(), {}, std::make_unique<PassthroughProcessor>(), &rates, otherEntry);
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, 96000.0, "another entry does not follow the rate");
	}
	{
		StreamOptions options = resamplingOptions();
		options.allowResampling = false;
		Rig rig(configFor(96000), options, {}, std::make_unique<PassthroughProcessor>(), &rates);
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, 96000.0, "an entry that does not resample reports the device rate");
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_OK, "it opens");
		harness.expectEqual(rig.wrapper->format().sampleRate, 96000.0, "at the device rate");
	}
	rates.remember(wrapperId, 44056, 96000);
	{
		Rig rig(configFor(96000), resamplingOptions(), {}, std::make_unique<PassthroughProcessor>(), &rates);
		rig.wrapper->getSampleRate(&rate);
		harness.expectEqual(rate, 96000.0, "a rate the entry cannot convert to falls back to the device rate");
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_OK, "and opens there");
	}
}

// Adobe Audition (#575) opens the device at the rate the driver reports when
// it starts, and sets none: the reporter's log has init, createBuffers,
// getSampleRate and start, nothing else. A rate chosen in its last run has to
// be the rate the driver reports then. Two stores over one registry stand in
// for the two runs.
TEST_CASE(ResamplingTests, testChosenRateCarriesToTheNextRun)
{
	const std::wstring audition = L"Adobe Audition.exe";
	FakeAsioConfig config = configFor(96000);
	config.minSize = 64;
	config.maxSize = 2048;
	config.preferredSize = 512;
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleRate = 44100;
	hostOptions.sineHz = 1000;
	hostOptions.outputScale = 0.25f;
	test::FakeRegistry registry;
	{
		RegistryChosenRates store(registry, audition);
		ApplicationRates rates(&store);
		Rig rig(config, resamplingOptions(), hostOptions, std::make_unique<PassthroughProcessor>(), &rates);
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 2048), ASE_OK, "the first run opens at the device rate");
		harness.expectEqual(rig.wrapper->setSampleRate(44100), ASE_OK, "and chooses the document's rate");
	}
	const std::wstring key = RegistryChosenRates::key(wrapperId, audition);
	harness.expect(key == L"HKEY_CURRENT_USER\\SOFTWARE\\EqualizerAPO\\ASIO Rates\\{C0FFEE09-1111-4222-8333-444455556666}\\Adobe Audition.exe",
		"the choice lives under the user's hive, per entry and per program");
	harness.expectEqual(registry.readDWORDValue(key, L"SampleRate"), 44100ul, "the chosen rate is stored");
	harness.expectEqual(registry.readDWORDValue(key, L"DeviceRate"), 96000ul, "with the device rate it was chosen at");

	RegistryChosenRates store(registry, audition);
	ApplicationRates rates(&store);
	Rig rig(config, resamplingOptions(), hostOptions, std::make_unique<PassthroughProcessor>(), &rates);
	harness.requireEqual(rig.host.createBuffers(rig.wrapper, 2048), ASE_OK, "the next run opens without choosing a rate");
	double rate = 0.0;
	rig.wrapper->getSampleRate(&rate);
	harness.expectEqual(rate, 44100.0, "at the rate it chose when it last ran");
	harness.expectEqual(rig.wrapper->format().sampleRate, 96000.0, "while the device keeps its own rate");
	harness.requireEqual(rig.wrapper->start(), ASE_OK, "the stream starts");
	rig.fake->pump(120);
	rig.wrapper->stop();
	checkTone(captured(rig), 1.0, 96000);
	harness.expectEqual(rig.host.resetRequests(), 0ul, "no reset is asked for");
	FakeAsioCounters counters;
	rig.fake->counters(&counters);
	harness.expectEqual(counters.setSampleRateCalls, 0ul, "the device rate is never set");
}

// A stored choice is carried only to the program that made it, only while the
// device runs at the rate it ran at then, and only when it reads back whole.
TEST_CASE(ResamplingTests, testStoredRateNeedsTheSameProgramAndDeviceRate)
{
	const std::wstring audition = L"Adobe Audition.exe";
	const std::wstring key = RegistryChosenRates::key(wrapperId, audition);
	const auto reported = [](test::FakeRegistry& registry, const std::wstring& program, double deviceRate) {
		RegistryChosenRates store(registry, program);
		ApplicationRates rates(&store);
		Rig rig(configFor(deviceRate), resamplingOptions(), {}, std::make_unique<PassthroughProcessor>(), &rates);
		double rate = 0.0;
		rig.wrapper->getSampleRate(&rate);
		return rate;
	};
	{
		test::FakeRegistry registry;
		registry.seedDword(key, L"SampleRate", 44100);
		registry.seedDword(key, L"DeviceRate", 96000);
		harness.expectEqual(reported(registry, audition, 96000), 44100.0, "the same program and device rate carry the choice");
		harness.expectEqual(reported(registry, L"foobar2000.exe", 96000), 96000.0, "another program starts at the device rate");
		harness.expectEqual(reported(registry, audition, 48000), 48000.0, "a device whose rate changed since is followed");
		harness.expectEqual(reported(registry, L"", 96000), 96000.0, "an unknown program keeps nothing");
	}
	{
		test::FakeRegistry registry;
		registry.seedString(key, L"SampleRate", L"44100");
		registry.seedDword(key, L"DeviceRate", 96000);
		harness.expectEqual(reported(registry, audition, 96000), 96000.0, "a value of another type is ignored");
	}
	{
		test::FakeRegistry registry;
		registry.seedDword(key, L"SampleRate", 44056);
		registry.seedDword(key, L"DeviceRate", 96000);
		harness.expectEqual(reported(registry, audition, 96000), 96000.0, "a stored rate the entry cannot convert to is not carried");
	}
	{
		test::FakeRegistry registry;
		RegistryChosenRates store(registry, audition);
		store.save(wrapperId, {44100.5, 96000});
		harness.expect(!registry.keyExists(key), "a fractional rate is not stored");
	}
}

TEST_CASE(ResamplingTests, testDeviceRateChangeReopensAtNewDeviceRate)
{
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleRate = 44100;
	hostOptions.sineHz = 1000;
	hostOptions.outputScale = 0.25f;
	test::TestDirectory directory(L"ResamplingRateChange");
	const std::wstring path = directory.trackFile(L"config.txt");
	{
		std::ofstream config(path);
		config << "Preamp: 0 dB\n";
	}
	StreamOptions options = resamplingOptions();
	options.configPath = path;
	Rig rig(configFor(), options, hostOptions, std::make_unique<InProcProcessor>());
	rig.open(512);
	rig.fake->pump(10);
	rig.fake->raiseSampleRateChange(48000);
	harness.expectEqual(rig.host.resetRequests(), 0ul, "an unchanged device rate does not reset the stream");
	rig.fake->raiseSampleRateChange(96000);
	harness.expectEqual(rig.host.resetRequests(), 1ul, "an external device rate change requests a reset");
	harness.expectEqual(rig.host.rateChanges(), 0ul, "the device's new rate is never handed to the application");
	double rate = 0.0;
	rig.wrapper->getSampleRate(&rate);
	harness.expectEqual(rate, 44100.0, "existing buffers keep their application rate after a device change");
	rig.fake->pump(10);
	harness.expectEqual(rig.wrapper->stats().staleBlocks, 20u, "both stale directions stop processing at the old device rate");
	rig.wrapper->disposeBuffers();
	rig.fake->clearRecords();
	rig.open(512);
	harness.expectEqual(rig.wrapper->format().sampleRate, 96000.0, "reopened engine uses the new device rate");
	rig.fake->getSampleRate(&rate);
	harness.expectEqual(rate, 96000.0, "reopening leaves the changed device rate alone");
	rig.fake->pump(200);
	rig.wrapper->stop();
	checkTone(captured(rig), 1.0, 96000);
	FakeAsioCounters counters;
	rig.fake->counters(&counters);
	harness.expectEqual(counters.setSampleRateCalls, 0ul, "neither initial nor reopened streams set the device rate");
	rig.wrapper->disposeBuffers();
	directory.removeAll();
}

TEST_CASE(ResamplingTests, testNotifiedRateChangeSilencesUntilReset)
{
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleRate = 44100;
	hostOptions.sineHz = 1000;
	hostOptions.outputScale = 0.25f;
	test::TestDirectory directory(L"ResamplingNotifiedRateChange");
	const std::wstring path = directory.trackFile(L"config.txt");
	{
		std::ofstream config(path);
		config << "Preamp: 0 dB\n";
	}
	StreamOptions options = resamplingOptions();
	options.configPath = path;
	Rig rig(configFor(), options, hostOptions, std::make_unique<InProcProcessor>());
	rig.open(512);
	rig.fake->pump(10);
	const size_t firstStaleInput = rig.host.inputRecord(0).size() / sizeof(int32_t) + 512u;
	const unsigned long switchesBefore = rig.host.switches();
	rig.fake->raiseSampleRateChange(96000);
	rig.fake->clearRecords();
	rig.fake->pump(10);
	harness.expectEqual(rig.host.resetRequests(), 1ul, "a notified device rate change requests one reset");
	harness.expect(rig.host.switches() > switchesBefore, "application callbacks continue while the changed stream is silent");
	harness.expect(allZero(captured(rig)), "notified rate change silences device output until reset");
	const auto& inputBytes = rig.host.inputRecord(0);
	harness.expect(allZero(decode(inputBytes.data(), inputBytes.size()), firstStaleInput),
		"notified rate change silences application input after the queued buffer");
	rig.wrapper->disposeBuffers();
	rig.fake->clearRecords();
	rig.open(512);
	harness.expectEqual(rig.wrapper->format().sampleRate, 96000.0, "reopened notified stream uses the new device rate");
	rig.fake->pump(200);
	rig.wrapper->stop();
	checkTone(captured(rig), 1.0, 96000);
	rig.wrapper->disposeBuffers();
	directory.removeAll();
}

TEST_CASE(ResamplingTests, testRateChangeInTimeInfoOnlyIsNoticed)
{
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleRate = 44100;
	hostOptions.sineHz = 1000;
	hostOptions.outputScale = 0.25f;
	test::TestDirectory directory(L"ResamplingTimeInfoRateChange");
	const std::wstring path = directory.trackFile(L"config.txt");
	{
		std::ofstream config(path);
		config << "Preamp: 0 dB\n";
	}
	StreamOptions options = resamplingOptions();
	options.configPath = path;
	Rig rig(configFor(), options, hostOptions, std::make_unique<InProcProcessor>());
	rig.open(512);
	rig.fake->pump(10);
	rig.fake->changeSampleRateSilently(96000);
	rig.fake->pump(1);
	harness.expectEqual(rig.host.resetRequests(), 1ul, "a time-info-only rate change requests reset");
	harness.expect(rig.wrapper->stats().staleBlocks > 0, "a time-info-only rate change marks the stream stale");
	rig.fake->clearRecords();
	rig.fake->pump(10);
	harness.expectEqual(rig.host.resetRequests(), 1ul, "repeated changed time info does not request another reset");
	harness.expect(allZero(captured(rig)), "a time-info-only rate change silences device output");
	rig.wrapper->disposeBuffers();
	rig.fake->clearRecords();
	rig.open(512);
	harness.expectEqual(rig.wrapper->format().sampleRate, 96000.0, "reopened time-info stream uses the new device rate");
	rig.fake->pump(200);
	rig.wrapper->stop();
	checkTone(captured(rig), 1.0, 96000);
	rig.wrapper->disposeBuffers();
	directory.removeAll();
}

TEST_CASE(ResamplingTests, testMeasuredExternalClockRateKeepsPlaying)
{
	FakeAsioConfig fakeConfig = configFor();
	fakeConfig.timeInfoRate = 47999.8;
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleRate = 44100;
	hostOptions.sineHz = 1000;
	hostOptions.outputScale = 0.25f;
	test::TestDirectory directory(L"ResamplingMeasuredClock");
	const std::wstring path = directory.trackFile(L"config.txt");
	{
		std::ofstream config(path);
		config << "Preamp: 0 dB\n";
	}
	StreamOptions options = resamplingOptions();
	options.configPath = path;
	Rig rig(fakeConfig, options, hostOptions, std::make_unique<InProcProcessor>());
	rig.open(512);
	rig.fake->pump(200);
	rig.wrapper->stop();
	harness.expectEqual(rig.host.resetRequests(), 0ul, "a measured external clock rate does not request reset");
	harness.expectEqual(rig.wrapper->stats().staleBlocks, uint64_t(0), "a measured external clock rate does not stale the stream");
	checkTone(captured(rig), 1.0);
	rig.wrapper->disposeBuffers();
	directory.removeAll();
}

TEST_CASE(ResamplingTests, testEqualRateResamplingStreamSilencesOnRateChange)
{
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleRate = 48000;
	hostOptions.sineHz = 1000;
	hostOptions.outputScale = 0.25f;
	test::TestDirectory directory(L"ResamplingEqualRateChange");
	const std::wstring path = directory.trackFile(L"config.txt");
	{
		std::ofstream config(path);
		config << "Preamp: 0 dB\n";
	}
	StreamOptions options = resamplingOptions();
	options.configPath = path;
	Rig rig(configFor(), options, hostOptions, std::make_unique<InProcProcessor>());
	rig.open(512, 48000);
	rig.fake->raiseSampleRateChange(96000);
	rig.fake->clearRecords();
	rig.fake->pump(10);
	harness.expectEqual(rig.host.resetRequests(), 1ul, "equal-rate resampling stream requests reset after a device rate change");
	harness.expect(allZero(captured(rig)), "equal-rate resampling stream silences device output after a rate change");
	const auto& inputBytes = rig.host.inputRecord(0);
	harness.expect(allZero(decode(inputBytes.data(), inputBytes.size())),
		"equal-rate resampling stream silences application input after a rate change");
	harness.expectEqual(rig.host.switches(), 10ul, "equal-rate stale stream keeps every application callback");
	harness.expectEqual(rig.wrapper->stats().staleBlocks, 20ull,
		"equal-rate stale stream counts both directions once per period");
	rig.wrapper->disposeBuffers();
	directory.removeAll();
}

TEST_CASE(ResamplingTests, testNoChosenRateFollowsDeviceBetweenStreams)
{
	Rig rig(configFor(), resamplingOptions(), {});
	for (const double deviceRate : {48000.0, 96000.0})
	{
		rig.fake->raiseSampleRateChange(deviceRate);
		double rate = 0.0;
		harness.requireEqual(rig.wrapper->getSampleRate(&rate), ASE_OK, "device rate is queried afresh before the stream");
		harness.expectEqual(rate, deviceRate, "an application without a selection follows the current device rate");
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_OK, "buffers open without setting a rate");
		harness.expectEqual(rig.wrapper->format().sampleRate, deviceRate, "engine uses the current device rate");
		if (deviceRate == 96000)
		{
			harness.requireEqual(rig.wrapper->setSampleRate(deviceRate), ASE_OK, "selecting the stream's existing rate is harmless");
			harness.expectEqual(rig.host.resetRequests(), 0ul, "the first explicit selection of an unchanged rate needs no reset");
		}
		rig.wrapper->disposeBuffers();
	}
}

TEST_CASE(ResamplingTests, testBufferCreationUsesOneDeviceRateForFrameCountAndConversion)
{
	for (const double deviceRate : {96000.0, 48000.0})
	{
		auto* fake = new FakeAsioDriver();
		const auto config = configFor(deviceRate);
		fake->configure(&config);
		auto* observed = new ObservedTarget(fake);
		fake->Release();
		auto* wrapper = new AsioWrapper(observed, wrapperId, CLSID_FakeAsioText,
			resamplingOptions(), std::make_unique<PassthroughProcessor>());
		observed->Release();
		asiotest::HostStub host({});
		host.openChannels(1, 1);
		harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "the scripted rate target initializes");
		harness.requireEqual(wrapper->setSampleRate(48000), ASE_OK, "the application selects 48 kHz");
		observed->firstRate = deviceRate;
		observed->secondRate = 48000.0;
		observed->scriptRates = true;
		const ASIOError result = host.createBuffers(wrapper, 64);
		harness.expectEqual(result, ASE_OK, "one valid rate snapshot opens the stream");
		harness.expectEqual(observed->rateReads, 1u, "buffer creation reads the device rate only once");
		observed->scriptRates = false;
		if (result == ASE_OK)
		{
			FakeAsioCounters counters;
			fake->counters(&counters);
			harness.expectEqual(counters.lastBufferSize, deviceRate == 96000.0 ? 128L : 64L,
				"the target buffer count follows the first device rate");
			harness.expectEqual(wrapper->format().sampleRate, deviceRate,
				"the processor format keeps the rate used to select device frames");
			const bool unsafe = wrapper->format().sampleRate == 48000.0 && counters.lastBufferSize != 64;
			harness.expectFalse(unsafe, "an unconverted stream never opens with mismatched host and device frames");
			// Do not pump the inconsistent pre-fix stream: its input copy would
			// write 128 frames into a 64-frame application allocation.
			if (!unsafe)
			{
				harness.requireEqual(wrapper->start(), ASE_OK, "the consistent stream starts");
				fake->pump(20);
				wrapper->stop();
				harness.expectEqual(host.switches(), 20ul, "the application receives its own 64-frame periods");
				harness.expectEqual(host.inputRecord(0).size(), size_t(5120), "twenty application periods contain 1280 four-byte samples");
			}
			host.disposeBuffers();
		}
		wrapper->Release();
	}
}

TEST_CASE(ResamplingTests, testMissingDeviceRateForwardsWithoutConversion)
{
	for (const long failure : {1L, 2L})
	for (const bool enabled : {false, true})
	{
		FakeAsioConfig config = configFor();
		config.failGetSampleRate = failure;
		StreamOptions options = resamplingOptions();
		options.allowResampling = enabled;
		Rig rig(config, options, {});
		harness.expectEqual(rig.wrapper->canSampleRate(192000), ASE_NoClock, "a missing device rate forwards unsupported rate queries");
		harness.expectEqual(rig.wrapper->canSampleRate(44100), ASE_OK, "a missing device rate forwards supported rate queries");
		harness.expectEqual(rig.wrapper->setSampleRate(192000), ASE_NoClock, "a missing device rate forwards a refused set");
		harness.expectEqual(rig.wrapper->setSampleRate(44100), ASE_OK, "a missing device rate forwards an accepted set");
		double rate = 0.0;
		harness.expectEqual(rig.wrapper->getSampleRate(&rate), ASE_NoClock, "a failed rate query is forwarded");
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.setSampleRateCalls, 2ul, "both setters reached the target");
		if (failure == 1)
		{
			harness.expectEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_HWMalfunction, "a permanently missing format fails exactly as with resampling off");
			continue;
		}
		harness.requireEqual(rig.host.createBuffers(rig.wrapper, 64), ASE_OK, "a target that reports its rate after buffer creation opens normally");
		harness.expectEqual(rig.wrapper->format().sampleRate, 44100.0, "the stream uses the forwarded rate unconverted");
		harness.requireEqual(rig.wrapper->start(), ASE_OK, "the unconverted stream starts");
		rig.fake->pump(20);
		harness.expectEqual(rig.host.switches(), 20ul, "fallback preserves one application callback per device period");
		rig.fake->raiseSampleRateChange(48000);
		harness.expectEqual(rig.host.lastRateChange(), 48000.0, "fallback forwards the device rate notification too");
	}
}

TEST_CASE(ResamplingTests, testFakeEndpointEntry)
{
	wasapi::EndpointSetup setup;
	setup.client = std::make_unique<asiotest::FakeEndpointClient>(5);
	setup.friendlyName = L"Rate bridge test endpoint";
	setup.channels = 2;
	setup.channelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
	setup.sampleRate = 48000;
	setup.minPeriodHns = wasapi::hnsFromFrames(256, setup.sampleRate);
	setup.container = {ASIOSTFloat32LSB, 32, 32, true};
	auto* target = new WasapiExclusiveTarget(std::move(setup), {});
	auto* observed = new ObservedTarget(target);
	target->Release();
	auto* wrapper = new AsioWrapper(observed, wrapperId, L"fake endpoint", resamplingOptions(), std::make_unique<PassthroughProcessor>());
	observed->Release();
	asiotest::HostStub::Options hostOptions;
	hostOptions.sampleType = ASIOSTFloat32LSB;
	asiotest::HostStub host(hostOptions);
	host.openChannels(0, 2);
	harness.requireEqual(wrapper->init(nullptr), ASIOTrue, "injected endpoint initializes without hardware");
	harness.requireEqual(wrapper->setSampleRate(44100), ASE_OK, "endpoint entry accepts converted application rate");
	harness.requireEqual(host.createBuffers(wrapper, 256), ASE_OK, "endpoint entry opens resampling buffers");
	host.onSwitch = &inspectEndpointClock;
	for (unsigned run = 0; run < 2; run++)
	{
		clockCheck = {wrapper, 0, 0, 256, true, observed, Clock::nanoseconds()};
		const unsigned long firstSwitch = host.switches();
		harness.requireEqual(wrapper->start(), ASE_OK, "endpoint entry starts");
		const ULONGLONG deadline = GetTickCount64() + 5000;
		while (host.switches() - firstSwitch < 40 && GetTickCount64() < deadline)
			Sleep(1);
		wrapper->stop();
		harness.expect(host.switches() - firstSwitch >= 40, "fake endpoint drives application through rate bridge");
		harness.expect(clockCheck.correct && clockCheck.calls >= 40, "each endpoint run starts both clocks at zero with current timestamps");
	}
	harness.expectEqual(wrapper->format().sampleRate, 48000.0, "endpoint engine uses device rate");
	double rate = 0.0;
	harness.requireEqual(observed->getSampleRate(&rate), ASE_OK, "the endpoint reports its rate");
	harness.expectEqual(rate, 48000.0, "the endpoint keeps its initial rate");
	harness.expectEqual(observed->setSampleRateCalls, 0u, "the wrapper never calls the endpoint rate setter");
	harness.expectEqual(host.rateChanges(), 0ul, "the endpoint clock is not sent to the application");
	wrapper->disposeBuffers();
	wrapper->Release();
}

TEST_CASE(ResamplingTests, testBridgeNoAudioOutcomesDiscardMutatedInputPlanes)
{
	for (const Outcome outcome : {Outcome::Off, Outcome::LateDropped, Outcome::Gone})
	{
		FakeAsioConfig config = configFor();
		// The fake supplies silence throughout this run; the impulse is far beyond it.
		// Nonzero processor planes must never replace those original input samples.
		config.inputImpulseFrame = 1000000;
		auto processor = std::make_unique<MutatingProcessor>(outcome, true);
		const MutatingProcessor* observed = processor.get();
		Rig rig(config, resamplingOptions(), {}, std::move(processor));
		rig.open(64);
		harness.requireEqual(rig.fake->pump(60), S_OK, "pump bridge fallback through converter history");
		harness.requireEqual(rig.wrapper->stop(), ASE_OK, "stop bridge fallback stream");
		harness.expectEqual(observed->calls, outcome == Outcome::Gone ? 1u : 120u,
			"bridge processing runs per direction until Gone makes it stop");
		harness.expect(rig.host.switches() > 30, "the application receives callbacks beyond converter startup");
		const auto& bytes = rig.host.inputRecord(0);
		harness.expect(allZero(decode(bytes.data(), bytes.size())),
			"Off, LateDropped and Gone preserve silent original input instead of nonzero processor planes");
	}
}

TEST_CASE(ResamplingTests, testOriginalAudioSurvivesProcessorOutcomesAndStaleResamplingIsSilent)
{
	std::vector<double> original;
	{
		Rig rig(configFor(), resamplingOptions(), {});
		rig.open(64);
		rig.fake->pump(60);
		rig.wrapper->stop();
		original = captured(rig);
	}
	for (const Outcome outcome : {Outcome::Off, Outcome::LateDropped, Outcome::Gone, Outcome::Processed})
	{
		Rig rig(configFor(), resamplingOptions(), {}, std::make_unique<MutatingProcessor>(outcome));
		rig.open(64);
		rig.fake->pump(30);
		if (outcome == Outcome::Processed)
			rig.wrapper->setSampleRate(96000);
		rig.fake->pump(30);
		rig.wrapper->stop();
		const auto result = captured(rig);
		harness.requireEqual(result.size(), original.size(), "fallback preserves output frame count");
		bool correct = true;
		for (size_t frame = 0; frame < result.size(); frame++)
		{
			double expected = original[frame];
			if (outcome == Outcome::Processed)
				expected = frame < 30u * 64u ? original[frame] * 0.25 : 0.0;
			correct = correct && std::abs(result[frame] - expected) <= 1e-9;
		}
		harness.expect(correct, "no-audio outcomes preserve originals and stale resampling buffers are silent");
		if (outcome == Outcome::Processed)
			harness.expectEqual(rig.wrapper->stats().staleBlocks, 60u, "both stale directions bypass processing");
	}
}

TEST_CASE(ResamplingTests, testPreferredAndSteppedSizes)
{
	for (const long granularity : {0L,24L})
	{
		FakeAsioConfig config = configFor();
		config.minSize = 40;
		config.maxSize = 400;
		config.preferredSize = 192;
		config.granularity = granularity;
		Rig rig(config, resamplingOptions(), {});
		rig.open(64);
		FakeAsioCounters counters;
		rig.fake->counters(&counters);
		harness.expectEqual(counters.lastBufferSize, granularity == 0 ? 192L : 64L, "fixed and arithmetic-progression sizes follow the target's rules");
	}
}

TEST_CASE(ResamplingTests, testGeometricBufferSizeTieChoosesSmaller)
{
	FakeAsioConfig config = configFor(40500);
	config.minSize = 36;
	config.maxSize = 81;
	config.granularity = 45;
	Rig rig(config, resamplingOptions(), {});
	rig.open(64, 48000);
	FakeAsioCounters counters;
	rig.fake->counters(&counters);
	harness.expectEqual(counters.lastBufferSize, 36L, "36 and 81 are equally far by ratio from 54; choose 36");
}
