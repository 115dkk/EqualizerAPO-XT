/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The ASIO probe: a console host that stands in for a DAW. It builds a
	wrapper over a target driver, runs a stream, and compares what reached
	the "hardware" with what the engine produces when fed the same signal
	directly. The two hashes agreeing is the transparency proof for whichever
	processor adapter is under test; the first-period hash agreeing is the
	readiness-barrier proof.

	Targets:   fake (the statically linked FakeAsioDriver),
	           dll:<path> (FakeAsioDriver.dll through DllGetClassObject, or a
	           live driver class when paired with --clsid {...}),
	           clsid:{...} (a real driver through CoCreateInstance; no pump,
	           the driver's own clock runs for --seconds),
	           wasapi:{...} (the built-in exclusive-mode target)
	Wrappers:  static (AsioWrapper linked in, processor chosen by --processor),
	           dll:<path> (EqualizerAPOAsio.dll through EapoAsioCreateWrapper),
	           none (the target is driven as it is; --processor does not
	           apply). With clsid:{wrapper CLSID} that is the product's own
	           registered entry, and the only wrapper in the stream is the
	           product's: no late or gone counts of an outer probe wrapper
	           are reported (audit #348 F14)
	Processors: inproc (two FilterEngines in this process), passthrough,
	           daemon-thread (the daemon adapter over the engine host running
	           on a thread in this process), daemon (the daemon adapter over
	           EqualizerAPOHost.exe, reached or started on --endpoint)
	Latency:   --latency-capture {endpoint GUID} writes a click train to a live
	           target, timestamps capture on the cable's far side, prints the
	           latency distribution and optionally writes --latency-csv rows.

	Exit codes: 0 ok, 1 usage, 2 the stream or latency capture could not be
	opened or started, 3 a hash mismatch, 4 too many late blocks, 5 no click
	was matched during a requested latency run.
*/

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <audioclient.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <mmreg.h>

#include "asio/AsioSdk.h"
#include "asio/AsioWrapper.h"
#include "asio/EntryOptions.h"
#include "asio/DaemonProcessor.h"
#include "asio/InProcProcessor.h"
#include "asio/ThreadHostLink.h"
#include "asio/Win32HostLink.h"
#include "asio/WasapiExclusiveTarget.h"
#include "asio/WrapperRecord.h"
#include "audio/ChannelLayout.h"
#include "engine/FilterEngine.h"
#include "platform/windows/ComPtr.h"
#include "platform/windows/Win32Resource.h"
#include "services/logging/Logging.h"
#include "Tests/AsioSupport/HostStub.h"
#include "Tests/AsioSupport/LatencyMatch.h"
#include "Tests/AsioSupport/SampleOracle.h"
#include "Tests/FakeAsioDriver/FakeAsio.h"
#include "Tests/ProbeSupport/CommandLine.h"
#include "Tests/ProbeSupport/Sha256.h"
#include "Tests/ProbeSupport/WasapiEndpoint.h"

using eapo::asio::AsioWrapper;
using eapo::asio::Direction;
using eapo::asio::IStreamProcessor;
using eapo::asio::Mode;
using eapo::asio::StreamOptions;
using eapo::asio::StreamStats;
using winutil::ComPtr;

namespace
{
	// {5C2B9E10-8D4F-4A7B-B3E6-0F1A2C3D4E5F}, shared with the DLL's probe entry.
	constexpr GUID probeWrapperClsid = {0x5c2b9e10, 0x8d4f, 0x4a7b, {0xb3, 0xe6, 0x0f, 0x1a, 0x2c, 0x3d, 0x4e, 0x5f}};

	struct Arguments
	{
		std::wstring target = L"fake";
		std::wstring targetDllClsid;
		std::wstring wrapper = L"static";
		std::wstring processor = L"inproc";
		std::wstring config;
		std::wstring mode = L"sync";
		long frames = 64;
		double rate = 48000.0;
		bool rateGiven = false;       // a real target is asked for --rate only when it was given
		long periods = 200;
		long paceUs = 0;
		long burst = 1;
		long inputs = 2;
		long outputs = 2;
		long sampleType = ASIOSTInt32LSB;
		unsigned seed = 1;
		unsigned hostSeed = 7;
		bool processInput = true;
		bool processOutput = true;
		bool callOutputReady = false;
		double seconds = 10.0;
		bool tone = false;
		double sineHz = 0.0;
		std::string expectSha;
		std::string expectFirstSha;
		std::string expectInputSha;
		long maxLate = 0;
		long traceSlowUs = 0;
		bool reference = true;
		bool beyondFloat32 = false;
		bool float64Samples = false;
		bool inputReserve = false;
		unsigned loopback = eapo::asio::loopbackNone;
		std::wstring daemonExe;
		std::wstring endpoint = L"EAPO.ASIO.probe";
		uint32_t deadlineUs = 0;
		std::wstring latencyCapture;
		unsigned clickIntervalMs = 500;
		std::wstring latencyCsv;
		long followerStarts = 1;       // with --follower-trace-ms: stop and start the stream again this many times in all
		long followerTraceMs = 0;      // > 0: print the drift follower's counters at this interval (wasapi targets)
	};

	// The wasapi target of this run, for --follower-trace-ms.
	eapo::asio::WasapiExclusiveTarget* traceTarget = nullptr;

	std::string narrow(const std::wstring& text)
	{
		std::string result;
		result.reserve(text.size());
		for (wchar_t c : text)
			result.push_back(c < 128 ? static_cast<char>(c) : '?');
		return result;
	}

	void printLoopback(const Arguments& a, long outputs)
	{
		if (a.loopback == eapo::asio::loopbackNone)
			return;
		std::printf("loopback inputs=%ld mode=%s\n", outputs,
			a.loopback == eapo::asio::loopbackBeforeConfig ? "before" : "after");
	}

	void usage()
	{
		std::fputs(
			"AsioProbe --target fake|dll:<driver.dll>|clsid:{...}|wasapi:{...}[,{...}] [--clsid {...}] --wrapper static|dll:<EqualizerAPOAsio.dll>|none\n"
			"          --processor inproc|passthrough|daemon-thread|daemon --config <config.txt> [--mode sync|pipelined]\n"
			"          [--daemon <EqualizerAPOHost.exe>] [--endpoint <name>] [--deadline-us N]\n"
			"          [--frames 64] [--rate 48000] [--periods 200] [--pace-us 0] [--burst 1] [--channels in,out] [--sample-type int16|int24|int32|float32|float64]\n"
			"          [--seed N] [--host-seed N] [--no-input] [--no-output] [--output-ready] [--float64-samples] [--loopback before|after]\n"
			"          [--expect-sha256 hex] [--expect-first-sha256 hex] [--expect-input-sha256 hex] [--max-late N] [--trace-slow us] [--no-reference] [--beyond-float32]\n"
			"          [--seconds 10] [--tone] [--sine Hz]   (live targets only)\n"
			"          [--latency-capture {capture endpoint GUID}] [--click-interval-ms 500] [--latency-csv <path>]\n"
			"          [--input-reserve] [--follower-trace-ms N [--follower-starts 1]]   (wasapi targets with two devices)\n", stderr);
	}

	bool parse(int argc, wchar_t** argv, Arguments& a)
	{
		probesupport::CommandLine commandLine;
		TCLAP::CmdLine& parser = commandLine.parser();
		TCLAP::MultiArg<std::string> targetArg("", "target", "", false, "value", parser);
		TCLAP::MultiArg<std::string> clsidArg("", "clsid", "", false, "value", parser);
		TCLAP::MultiArg<std::string> wrapperArg("", "wrapper", "", false, "value", parser);
		TCLAP::MultiArg<std::string> processorArg("", "processor", "", false, "value", parser);
		TCLAP::MultiArg<std::string> configArg("", "config", "", false, "value", parser);
		TCLAP::MultiArg<std::string> modeArg("", "mode", "", false, "value", parser);
		TCLAP::MultiArg<std::string> framesArg("", "frames", "", false, "value", parser);
		TCLAP::MultiArg<std::string> rateArg("", "rate", "", false, "value", parser);
		TCLAP::MultiArg<std::string> periodsArg("", "periods", "", false, "value", parser);
		TCLAP::MultiArg<std::string> paceArg("", "pace-us", "", false, "value", parser);
		TCLAP::MultiArg<std::string> burstArg("", "burst", "", false, "value", parser);
		TCLAP::MultiArg<std::string> secondsArg("", "seconds", "", false, "value", parser);
		TCLAP::MultiArg<std::string> seedArg("", "seed", "", false, "value", parser);
		TCLAP::MultiArg<std::string> hostSeedArg("", "host-seed", "", false, "value", parser);
		TCLAP::MultiArg<std::string> maxLateArg("", "max-late", "", false, "value", parser);
		TCLAP::MultiArg<std::string> traceSlowArg("", "trace-slow", "", false, "value", parser);
		TCLAP::MultiArg<std::string> daemonArg("", "daemon", "", false, "value", parser);
		TCLAP::MultiArg<std::string> endpointArg("", "endpoint", "", false, "value", parser);
		TCLAP::MultiArg<std::string> deadlineArg("", "deadline-us", "", false, "value", parser);
		TCLAP::MultiArg<std::string> latencyCaptureArg("", "latency-capture", "", false, "value", parser);
		TCLAP::MultiArg<std::string> clickIntervalArg("", "click-interval-ms", "", false, "value", parser);
		TCLAP::MultiArg<std::string> latencyCsvArg("", "latency-csv", "", false, "value", parser);
		TCLAP::MultiArg<std::string> followerTraceArg("", "follower-trace-ms", "", false, "value", parser);
		TCLAP::MultiArg<std::string> followerStartsArg("", "follower-starts", "", false, "value", parser);
		TCLAP::MultiArg<std::string> channelsArg("", "channels", "", false, "value", parser);
		TCLAP::MultiArg<std::string> sampleTypeArg("", "sample-type", "", false, "value", parser);
		TCLAP::MultiArg<std::string> loopbackArg("", "loopback", "", false, "value", parser);
		TCLAP::MultiArg<std::string> expectShaArg("", "expect-sha256", "", false, "value", parser);
		TCLAP::MultiArg<std::string> expectFirstShaArg("", "expect-first-sha256", "", false, "value", parser);
		TCLAP::MultiArg<std::string> expectInputShaArg("", "expect-input-sha256", "", false, "value", parser);
		TCLAP::MultiSwitchArg noInputArg("", "no-input", "", parser);
		TCLAP::MultiSwitchArg noOutputArg("", "no-output", "", parser);
		TCLAP::MultiSwitchArg outputReadyArg("", "output-ready", "", parser);
		TCLAP::MultiSwitchArg noReferenceArg("", "no-reference", "", parser);
		TCLAP::MultiSwitchArg beyondFloat32Arg("", "beyond-float32", "", parser);
		TCLAP::MultiSwitchArg float64SamplesArg("", "float64-samples", "", parser);
		TCLAP::MultiSwitchArg inputReserveArg("", "input-reserve", "", parser);
		TCLAP::MultiSwitchArg toneArg("", "tone", "", parser);
		TCLAP::MultiArg<std::string> sineArg("", "sine", "", false, "value", parser);
		if (!commandLine.parse(argc, argv))
			return false;

		if (targetArg.isSet())
			a.target = probesupport::lastWide(targetArg);
		if (clsidArg.isSet())
			a.targetDllClsid = probesupport::lastWide(clsidArg);
		if (wrapperArg.isSet())
			a.wrapper = probesupport::lastWide(wrapperArg);
		if (processorArg.isSet())
			a.processor = probesupport::lastWide(processorArg);
		if (configArg.isSet())
			a.config = probesupport::lastWide(configArg);
		if (modeArg.isSet())
			a.mode = probesupport::lastWide(modeArg);
		if (framesArg.isSet())
			a.frames = std::wcstol(probesupport::lastWide(framesArg).c_str(), nullptr, 10);
		if (rateArg.isSet())
		{
			a.rate = std::wcstod(probesupport::lastWide(rateArg).c_str(), nullptr);
			a.rateGiven = true;
		}
		if (periodsArg.isSet())
			a.periods = std::wcstol(probesupport::lastWide(periodsArg).c_str(), nullptr, 10);
		if (paceArg.isSet())
			a.paceUs = std::wcstol(probesupport::lastWide(paceArg).c_str(), nullptr, 10);
		if (burstArg.isSet())
			a.burst = std::wcstol(probesupport::lastWide(burstArg).c_str(), nullptr, 10);
		if (secondsArg.isSet())
			a.seconds = std::wcstod(probesupport::lastWide(secondsArg).c_str(), nullptr);
		if (seedArg.isSet())
			a.seed = static_cast<unsigned>(std::wcstoul(probesupport::lastWide(seedArg).c_str(), nullptr, 10));
		if (hostSeedArg.isSet())
			a.hostSeed = static_cast<unsigned>(std::wcstoul(probesupport::lastWide(hostSeedArg).c_str(), nullptr, 10));
		if (maxLateArg.isSet())
			a.maxLate = std::wcstol(probesupport::lastWide(maxLateArg).c_str(), nullptr, 10);
		if (traceSlowArg.isSet())
			a.traceSlowUs = std::wcstol(probesupport::lastWide(traceSlowArg).c_str(), nullptr, 10);
		if (daemonArg.isSet())
			a.daemonExe = probesupport::lastWide(daemonArg);
		if (endpointArg.isSet())
			a.endpoint = probesupport::lastWide(endpointArg);
		if (deadlineArg.isSet())
		{
			StreamOptions options;
			eapo::asio::WrapperRecords::parseEntryOptionText(options, L"deadline", probesupport::lastWide(deadlineArg));
			a.deadlineUs = options.deadlineUs;
		}
		if (latencyCaptureArg.isSet())
			a.latencyCapture = probesupport::lastWide(latencyCaptureArg);
		for (const std::string& intervalText : clickIntervalArg.getValue())
		{
			const std::wstring intervalValue = probesupport::utf16(intervalText);
			wchar_t* end = nullptr;
			const unsigned long long interval = std::wcstoull(intervalValue.c_str(), &end, 10);
			if (intervalValue.empty() || intervalValue.front() == L'-' || end == intervalValue.c_str()
				|| *end != L'\0' || interval > UINT_MAX)
				return false;
			a.clickIntervalMs = static_cast<unsigned>(interval);
		}
		if (latencyCsvArg.isSet())
			a.latencyCsv = probesupport::lastWide(latencyCsvArg);
		if (followerTraceArg.isSet())
			a.followerTraceMs = std::wcstol(probesupport::lastWide(followerTraceArg).c_str(), nullptr, 10);
		if (followerStartsArg.isSet())
			a.followerStarts = (std::max)(1L, std::wcstol(probesupport::lastWide(followerStartsArg).c_str(), nullptr, 10));
		for (const std::string& channelsText : channelsArg.getValue())
		{
			const std::wstring channels = probesupport::utf16(channelsText);
			const size_t comma = channels.find(L',');
			if (comma == std::wstring::npos)
				return false;
			a.inputs = std::wcstol(channels.substr(0, comma).c_str(), nullptr, 10);
			a.outputs = std::wcstol(channels.substr(comma + 1).c_str(), nullptr, 10);
		}
		for (const std::string& typeText : sampleTypeArg.getValue())
		{
			const std::wstring type = probesupport::utf16(typeText);
			if (type == L"int16")
				a.sampleType = ASIOSTInt16LSB;
			else if (type == L"int24")
				a.sampleType = ASIOSTInt24LSB;
			else if (type == L"int32")
				a.sampleType = ASIOSTInt32LSB;
			else if (type == L"float32")
				a.sampleType = ASIOSTFloat32LSB;
			else if (type == L"float64")
				a.sampleType = ASIOSTFloat64LSB;
			else
				return false;
		}
		for (const std::string& loopbackText : loopbackArg.getValue())
		{
			const std::wstring loopback = probesupport::utf16(loopbackText);
			if (loopback == L"before")
				a.loopback = eapo::asio::loopbackBeforeConfig;
			else if (loopback == L"after")
				a.loopback = eapo::asio::loopbackAfterConfig;
			else
				return false;
		}
		if (expectShaArg.isSet())
			a.expectSha = narrow(probesupport::lastWide(expectShaArg));
		if (expectFirstShaArg.isSet())
			a.expectFirstSha = narrow(probesupport::lastWide(expectFirstShaArg));
		if (expectInputShaArg.isSet())
			a.expectInputSha = narrow(probesupport::lastWide(expectInputShaArg));
		a.processInput = noInputArg.getValue() == 0;
		a.processOutput = noOutputArg.getValue() == 0;
		a.callOutputReady = outputReadyArg.getValue() != 0;
		a.reference = noReferenceArg.getValue() == 0;
		a.beyondFloat32 = beyondFloat32Arg.getValue() != 0;
		a.float64Samples = float64SamplesArg.getValue() != 0;
		a.inputReserve = inputReserveArg.getValue() != 0;
		a.tone = toneArg.getValue() != 0;
		if (sineArg.isSet())
			a.sineHz = std::wcstod(probesupport::lastWide(sineArg).c_str(), nullptr);

		const bool dllTarget = a.target.starts_with(L"dll:");
		const bool liveTarget = a.target.starts_with(L"clsid:") || a.target.starts_with(L"wasapi:")
			|| (dllTarget && !a.targetDllClsid.empty());
		return a.frames > 0 && a.periods > 0 && a.rate > 0.0 && a.burst > 0 && a.traceSlowUs >= 0
			&& a.clickIntervalMs >= 50 && (a.targetDllClsid.empty() || dllTarget)
			&& (a.loopback == eapo::asio::loopbackNone || a.wrapper != L"none")
			&& (a.latencyCapture.empty() || (liveTarget && a.seconds > 0.0))
			&& (a.latencyCsv.empty() || !a.latencyCapture.empty());
	}

	// A DLL the probe loaded. Deliberately never freed: COM objects created
	// from it may still be releasing during teardown, and the process is
	// exiting.
	struct Module
	{
		HMODULE handle = nullptr;
	};

	ComPtr<IASIO> loadFromDll(const std::wstring& path, const CLSID& clsid, Module& module)
	{
		ComPtr<IASIO> driver;
		module.handle = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (module.handle == nullptr)
		{
			std::fwprintf(stderr, L"AsioProbe: cannot load %s (error %lu)\n", path.c_str(), GetLastError());
			return driver;
		}
		typedef HRESULT (STDAPICALLTYPE* GetClassObject)(REFCLSID, REFIID, void**);
		GetClassObject getClassObject = reinterpret_cast<GetClassObject>(GetProcAddress(module.handle, "DllGetClassObject"));
		if (getClassObject == nullptr)
		{
			std::fwprintf(stderr, L"AsioProbe: %s exports no DllGetClassObject\n", path.c_str());
			return driver;
		}
		ComPtr<IClassFactory> factory;
		HRESULT hr = getClassObject(clsid, IID_IClassFactory, reinterpret_cast<void**>(factory.put()));
		if (FAILED(hr) || !factory)
		{
			std::fwprintf(stderr, L"AsioProbe: DllGetClassObject failed with 0x%08x\n", static_cast<unsigned>(hr));
			return driver;
		}
		hr = factory->CreateInstance(nullptr, clsid, reinterpret_cast<void**>(driver.put()));
		if (FAILED(hr) || !driver)
		{
			std::fwprintf(stderr, L"AsioProbe: CreateInstance failed with 0x%08x\n", static_cast<unsigned>(hr));
			driver.reset();
		}
		return driver;
	}

	ComPtr<IASIO> loadRealDriver(const std::wstring& clsidText)
	{
		ComPtr<IASIO> driver;
		CLSID clsid;
		if (FAILED(CLSIDFromString(clsidText.c_str(), &clsid)))
		{
			std::fwprintf(stderr, L"AsioProbe: %s is not a CLSID\n", clsidText.c_str());
			return driver;
		}
		const HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, clsid, reinterpret_cast<void**>(driver.put()));
		if (FAILED(hr) || !driver)
		{
			std::fwprintf(stderr, L"AsioProbe: CoCreateInstance(%s) failed with 0x%08x\n", clsidText.c_str(), static_cast<unsigned>(hr));
			driver.reset();
		}
		return driver;
	}

	ComPtr<IASIO> wrapThroughDll(const std::wstring& path, IASIO* target, const std::wstring& targetClsid, const Arguments& a, Module& module)
	{
		ComPtr<IASIO> wrapper;
		module.handle = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (module.handle == nullptr)
		{
			std::fwprintf(stderr, L"AsioProbe: cannot load %s (error %lu)\n", path.c_str(), GetLastError());
			return wrapper;
		}
		typedef HRESULT (__stdcall* CreateWrapper)(IASIO*, const wchar_t*, const wchar_t*, const wchar_t*, IASIO**);
		CreateWrapper create = reinterpret_cast<CreateWrapper>(GetProcAddress(module.handle, "EapoAsioCreateWrapper"));
		if (create == nullptr)
		{
			std::fwprintf(stderr, L"AsioProbe: %s exports no EapoAsioCreateWrapper\n", path.c_str());
			return wrapper;
		}
		std::wstring options = L"output=" + std::wstring(a.processOutput ? L"1" : L"0")
			+ L";input=" + std::wstring(a.processInput ? L"1" : L"0")
			+ L";float64=" + std::wstring(a.float64Samples ? L"1" : L"0")
			+ L";reserve=" + std::wstring(a.inputReserve ? L"1" : L"0")
			+ L";loopback=" + std::to_wstring(a.loopback)
			+ L";mode=" + a.mode + L";deadline=" + std::to_wstring(a.deadlineUs)
			+ L";endpoint=" + a.endpoint + L";daemon=" + a.daemonExe + L";config=" + a.config;
		const HRESULT hr = create(target, targetClsid.c_str(), options.c_str(), a.processor.c_str(), wrapper.put());
		if (FAILED(hr) || !wrapper)
		{
			std::fwprintf(stderr, L"AsioProbe: EapoAsioCreateWrapper failed with 0x%08x\n", static_cast<unsigned>(hr));
			wrapper.reset();
		}
		return wrapper;
	}

	// Runs the engine directly over the same quantized signal the wrapper
	// saw, one period at a time, and returns the per-channel byte streams
	// in the layout each side records. shiftPeriods is the delay the stream
	// reported, in periods: that many periods of silence come first, and the
	// last that many never leave.
	void computeReference(const Arguments& a, long hostType, const asiotest::HostStub& host, bool capture,
		long shiftPeriods, bool float32Seam, std::vector<std::vector<unsigned char>>& records,
		std::vector<unsigned char>& firstPeriod)
	{
		const long channels = capture ? a.inputs : a.outputs;
		const long recordType = capture ? hostType : a.sampleType;
		const unsigned recordSampleBytes = asiotest::oracle::bytesPerSample(recordType);
		records.assign(static_cast<size_t>(channels), std::vector<unsigned char>());
		firstPeriod.clear();
		if (channels == 0 || recordSampleBytes == 0)
			return;

		std::unique_ptr<FilterEngine> engine;
		const bool filtering = a.wrapper != L"none" && a.processor != L"passthrough"
			&& (capture ? a.processInput : a.processOutput);
		if (shiftPeriods > 0)
		{
			std::vector<double> zeros(static_cast<size_t>(a.frames), 0.0);
			std::vector<unsigned char> silence(static_cast<size_t>(recordSampleBytes) * a.frames);
			asiotest::oracle::encode(recordType, zeros.data(), silence.data(), zeros.size());
			for (long channel = 0; channel < channels; channel++)
			{
				for (long period = 0; period < shiftPeriods; period++)
					records[static_cast<size_t>(channel)].insert(
						records[static_cast<size_t>(channel)].end(), silence.begin(), silence.end());
			}
		}
		if (filtering)
		{
			engine = std::make_unique<FilterEngine>();
			EngineSetup setup{EngineHost::Test};
			setup.sampleRate = static_cast<float>(a.rate);
			setup.inputChannelCount = static_cast<unsigned>(channels);
			setup.realChannelCount = static_cast<unsigned>(channels);
			setup.outputChannelCount = static_cast<unsigned>(channels);
			setup.channelMask = static_cast<unsigned>(ChannelLayout::getAsioChannelMask(static_cast<int>(channels)));
			setup.maxFrameCount = static_cast<unsigned>(a.frames);
			setup.customPath = a.config;
			setup.capture = capture;
			setup.deviceName = L"FakeAsio";
			setup.connectionName = L"ASIO";
			setup.deviceGuid = CLSID_FakeAsioText;
			engine->initialize(setup);
		}

		std::vector<double> interleaved(static_cast<size_t>(channels) * a.frames);
		std::vector<double> channelSamples(static_cast<size_t>(a.frames));
		std::vector<unsigned char> sourceBytes(8);
		std::vector<unsigned char> recordBytes(static_cast<size_t>(recordSampleBytes) * a.frames);
		const long referencePeriods = a.periods - shiftPeriods;
		for (long period = 0; period < referencePeriods; period++)
		{
			for (long frame = 0; frame < a.frames; frame++)
			{
				const uint64_t index = static_cast<uint64_t>(period) * a.frames + frame;
				for (long channel = 0; channel < channels; channel++)
				{
					const long sourceType = capture ? a.sampleType : hostType;
					double value = capture ? FakeAsioDriver::generatorValue(a.seed, channel, index, true)
						: host.outputValue(channel, index);
					asiotest::oracle::encode(sourceType, &value, sourceBytes.data(), 1);
					asiotest::oracle::decode(sourceType, sourceBytes.data(), &value, 1);
					if (filtering && float32Seam)
						value = asiotest::oracle::throughFloat32(value);
					interleaved[static_cast<size_t>(frame) * channels + channel] = value;
				}
			}
			if (engine != nullptr)
				engine->process(interleaved.data(), interleaved.data(), static_cast<unsigned>(a.frames));
			for (long channel = 0; channel < channels; channel++)
			{
				for (long frame = 0; frame < a.frames; frame++)
				{
					double value = interleaved[static_cast<size_t>(frame) * channels + channel];
					channelSamples[static_cast<size_t>(frame)] = filtering && float32Seam
						? asiotest::oracle::throughFloat32(value) : value;
				}
				asiotest::oracle::encode(recordType, channelSamples.data(), recordBytes.data(), channelSamples.size());
				records[static_cast<size_t>(channel)].insert(
					records[static_cast<size_t>(channel)].end(), recordBytes.begin(), recordBytes.end());
				if (period == 0)
					firstPeriod.insert(firstPeriod.end(), recordBytes.begin(), recordBytes.end());
			}
		}
	}

	std::string hashOf(const std::vector<std::vector<unsigned char>>& records)
	{
		std::vector<unsigned char> all;
		for (const std::vector<unsigned char>& record : records)
			all.insert(all.end(), record.begin(), record.end());
		return probesupport::sha256Hex(all);
	}

	void printProfile(const AsioWrapper* staticWrapper)
	{
		const eapo::asio::HandoffProfile* profile = staticWrapper != nullptr ? staticWrapper->processor()->profile() : nullptr;
		if (profile == nullptr)
			return;
		const eapo::asio::HandoffProfile& p = *profile;
		std::printf("handoff deadline=%u us; max dispatch=%u service=%u return=%u us over %llu completed\n",
			p.deadlineUs, p.maxDispatchUs, p.maxServiceUs, p.maxReturnUs, static_cast<unsigned long long>(p.completed));
		std::printf("round-trip <100us=%llu <200=%llu <500=%llu <1000=%llu <2000=%llu >=2000=%llu\n",
			static_cast<unsigned long long>(p.roundTripBuckets[0]), static_cast<unsigned long long>(p.roundTripBuckets[1]),
			static_cast<unsigned long long>(p.roundTripBuckets[2]), static_cast<unsigned long long>(p.roundTripBuckets[3]),
			static_cast<unsigned long long>(p.roundTripBuckets[4]), static_cast<unsigned long long>(p.roundTripBuckets[5]));
	}

	// --trace-slow: after each pumped period, a call at or above the
	// threshold, or one that came back Late, with its block number.
	void traceSlowCalls(const Arguments& a, const AsioWrapper* staticWrapper, uint64_t (&lateSeen)[eapo::asio::directionCount])
	{
		if (a.traceSlowUs == 0 || staticWrapper == nullptr)
			return;
		const StreamStats& stats = staticWrapper->stats();
		for (unsigned slot = 0; slot < eapo::asio::directionCount; slot++)
		{
			const bool late = stats.late[slot] != lateSeen[slot];
			lateSeen[slot] = stats.late[slot];
			if (late || stats.lastProcessUs[slot] >= static_cast<uint32_t>(a.traceSlowUs))
			{
				std::fprintf(stderr, "AsioProbe: %s process direction=%s block=%llu elapsed=%u us late-total=%llu\n",
					late ? "late" : "slow", slot == static_cast<unsigned>(Direction::Output) ? "output" : "input",
					static_cast<unsigned long long>(stats.blocks[slot]), stats.lastProcessUs[slot],
					static_cast<unsigned long long>(stats.late[slot]));
			}
		}
	}

	int runFakeStream(const Arguments& a, IASIO* target, IASIO* wrapper, IFakeAsioControl* control, AsioWrapper* staticWrapper)
	{
		if (wrapper->init(nullptr) == ASIOFalse)
		{
			char message[124] = {};
			wrapper->getErrorMessage(message);
			std::fprintf(stderr, "AsioProbe: init failed: %s\n", message);
			return 2;
		}
		if (a.loopback != eapo::asio::loopbackNone)
		{
			long inputs = 0, outputs = 0;
			if (wrapper->getChannels(&inputs, &outputs) != ASE_OK)
			{
				std::fputs("AsioProbe: cannot read the wrapper's loopback channels\n", stderr);
				return 2;
			}
			printLoopback(a, outputs);
		}
		ASIOChannelInfo channelInfo = {};
		channelInfo.channel = 0;
		channelInfo.isInput = a.outputs > 0 ? ASIOFalse : ASIOTrue;
		if (wrapper->getChannelInfo(&channelInfo) != ASE_OK)
		{
			std::fputs("AsioProbe: cannot read the wrapper's sample type\n", stderr);
			return 2;
		}
		const long hostType = channelInfo.type;
		std::printf("sample-types host=%ld target=%ld\n", hostType, a.sampleType);
		if (a.float64Samples && hostType != ASIOSTFloat64LSB)
		{
			std::fprintf(stderr, "AsioProbe: --float64-samples was given but the wrapper reports sample type %ld\n", hostType);
			return 2;
		}
		asiotest::HostStub::Options hostOptions;
		hostOptions.sampleType = hostType;
		hostOptions.outputSeed = a.hostSeed;
		hostOptions.callOutputReady = a.callOutputReady;
		hostOptions.fullPrecision = true;
		// The fake driver calls back on the thread that pumps it; a DAW's
		// callback thread runs under MMCSS Pro Audio, so this one does too.
		hostOptions.proAudioCallback = true;
		asiotest::HostStub host(hostOptions);
		host.openChannels(a.inputs, a.outputs);

		ASIOError error = host.createBuffers(wrapper, a.frames);
		if (error != ASE_OK)
		{
			char message[124] = {};
			wrapper->getErrorMessage(message);
			std::fprintf(stderr, "AsioProbe: createBuffers failed with %ld: %s\n", error, message);
			return 2;
		}
		// What the stream reports against what the target alone reports for
		// the same buffers: the difference is the delay the processor added,
		// the one number both the reference and the first-period check take
		// the shift from. Driven directly (--wrapper none) the two are one
		// driver and the shift is zero. The wrapper also reports the
		// configuration's fixed delay (audit #566 question 8); the reference
		// already holds it, and the whole-block division drops it as long as
		// it is shorter than a block (probe-config.txt delays by 3 samples).
		long inputLatency = 0, outputLatency = 0;
		wrapper->getLatencies(&inputLatency, &outputLatency);
		long targetInputLatency = 0, targetOutputLatency = 0;
		target->getLatencies(&targetInputLatency, &targetOutputLatency);
		const long inputShift = (inputLatency - targetInputLatency) / a.frames;
		const long outputShift = (outputLatency - targetOutputLatency) / a.frames;
		error = wrapper->start();
		if (error != ASE_OK)
		{
			char message[124] = {};
			wrapper->getErrorMessage(message);
			std::fprintf(stderr, "AsioProbe: start failed with %ld: %s\n", error, message);
			return 2;
		}
		if (a.paceUs > 0)
		{
			// Real hardware paces buffer switches one period apart; the pipelined
			// callback's zero-wait design counts on that grace, so a paced pump
			// gives the engine host wall time between periods instead of the
			// deterministic back-to-back default. --burst pumps more than one
			// period back-to-back before that single wait, standing in for a
			// host that delivers callbacks in bursts rather than one per wait.
			uint64_t lateSeen[eapo::asio::directionCount] = {};
			HANDLE pacer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
			if (pacer == nullptr)
				pacer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
			for (long p = 0; p < a.periods; p += a.burst)
			{
				const long count = a.burst < a.periods - p ? a.burst : a.periods - p;
				for (long k = 0; k < count; k++)
				{
					control->pump(1);
					traceSlowCalls(a, staticWrapper, lateSeen);
				}
				if (pacer != nullptr)
				{
					LARGE_INTEGER due;
					due.QuadPart = -static_cast<LONGLONG>(a.paceUs) * 10;
					SetWaitableTimer(pacer, &due, 0, nullptr, nullptr, FALSE);
					WaitForSingleObject(pacer, INFINITE);
				}
			}
			if (pacer != nullptr)
				CloseHandle(pacer);
		}
		else
		{
			control->pump(a.periods);
		}
		wrapper->stop();

		StreamStats stats;
		if (staticWrapper != nullptr)
			stats = staticWrapper->stats();
		printProfile(staticWrapper);
		wrapper->disposeBuffers();

		std::vector<std::vector<unsigned char>> outputs(static_cast<size_t>(a.outputs));
		std::vector<unsigned char> firstPeriod;
		for (long c = 0; c < a.outputs; c++)
		{
			const unsigned char* data = nullptr;
			unsigned long bytes = 0;
			control->capturedOutput(c, &data, &bytes);
			outputs[static_cast<size_t>(c)].assign(data, data + bytes);
			const size_t periodBytes = static_cast<size_t>(asiotest::oracle::bytesPerSample(a.sampleType)) * a.frames;
			const size_t skip = static_cast<size_t>(outputShift) * periodBytes;
			if (bytes >= skip + periodBytes)
				firstPeriod.insert(firstPeriod.end(), data + skip, data + skip + periodBytes);
		}
		std::vector<std::vector<unsigned char>> inputs(static_cast<size_t>(a.inputs));
		for (long c = 0; c < a.inputs; c++)
			inputs[static_cast<size_t>(c)] = host.inputRecord(static_cast<size_t>(c));

		const std::string outputSha = hashOf(outputs);
		const std::string firstSha = probesupport::sha256Hex(firstPeriod);
		const std::string inputSha = hashOf(inputs);
		std::printf("output-sha256 %s\nfirst-period-sha256 %s\ninput-sha256 %s\n", outputSha.c_str(), firstSha.c_str(), inputSha.c_str());
		std::printf("latency input=%ld output=%ld frames\n", inputLatency, outputLatency);
		if (staticWrapper != nullptr)
		{
			std::printf("blocks out=%llu in=%llu late out=%llu in=%llu gone out=%llu in=%llu stale=%u\n",
				static_cast<unsigned long long>(stats.blocks[0]), static_cast<unsigned long long>(stats.blocks[1]),
				static_cast<unsigned long long>(stats.late[0]), static_cast<unsigned long long>(stats.late[1]),
				static_cast<unsigned long long>(stats.gone[0]), static_cast<unsigned long long>(stats.gone[1]), stats.staleBlocks);
			std::printf("process-us max out=%u in=%u\n", stats.maxProcessUs[0], stats.maxProcessUs[1]);
		}

		int result = 0;
		if (a.reference)
		{
			std::vector<std::vector<unsigned char>> referenceOutputs, referenceInputs;
			std::vector<std::vector<unsigned char>> float32Outputs, float32Inputs;
			std::vector<unsigned char> referenceFirst, referenceFirstInput, float32First, float32FirstInput;
			computeReference(a, hostType, host, false, outputShift, false, referenceOutputs, referenceFirst);
			computeReference(a, hostType, host, true, inputShift, false, referenceInputs, referenceFirstInput);
			computeReference(a, hostType, host, false, outputShift, true, float32Outputs, float32First);
			computeReference(a, hostType, host, true, inputShift, true, float32Inputs, float32FirstInput);
			const std::string referenceOutputSha = hashOf(referenceOutputs);
			const std::string referenceFirstSha = probesupport::sha256Hex(referenceFirst);
			const std::string referenceInputSha = hashOf(referenceInputs);
			const std::string float32OutputSha = hashOf(float32Outputs);
			const std::string float32InputSha = hashOf(float32Inputs);
			std::printf("reference-output-sha256 %s\nreference-first-period-sha256 %s\nreference-input-sha256 %s\n",
				referenceOutputSha.c_str(), referenceFirstSha.c_str(), referenceInputSha.c_str());
			std::printf("float32-seam-output-sha256 %s\nfloat32-seam-input-sha256 %s\n",
				float32OutputSha.c_str(), float32InputSha.c_str());
			if (outputSha != referenceOutputSha)
			{
				std::fputs("AsioProbe: the output that reached the target differs from the engine's direct output\n", stderr);
				if (outputSha == float32OutputSha)
					std::fputs("AsioProbe: the output is what a float32 seam produces, not the engine's double output\n", stderr);
				result = 3;
			}
			if (firstSha != referenceFirstSha)
			{
				std::fputs("AsioProbe: the first period is not the engine's first period (readiness barrier)\n", stderr);
				result = 3;
			}
			if (inputSha != referenceInputSha)
			{
				std::fputs("AsioProbe: the input the host received differs from the engine's direct capture output\n", stderr);
				if (inputSha == float32InputSha)
					std::fputs("AsioProbe: the input the host received is what a float32 seam produces, not the engine's double output\n", stderr);
				result = 3;
			}
			const bool outputFiltered = a.outputs > 0 && a.wrapper != L"none" && a.processor != L"passthrough" && a.processOutput;
			const bool inputFiltered = a.inputs > 0 && a.wrapper != L"none" && a.processor != L"passthrough" && a.processInput;
			if (a.beyondFloat32 && outputFiltered && float32OutputSha == referenceOutputSha)
			{
				std::fputs("AsioProbe: this run cannot tell a float32 seam from a double one (--beyond-float32)\n", stderr);
				result = 3;
			}
			if (a.beyondFloat32 && inputFiltered && float32InputSha == referenceInputSha)
			{
				std::fputs("AsioProbe: this run cannot tell a float32 seam from a double one (--beyond-float32)\n", stderr);
				result = 3;
			}
		}
		if (!a.expectSha.empty() && outputSha != a.expectSha)
		{
			std::fputs("AsioProbe: output hash differs from --expect-sha256\n", stderr);
			result = 3;
		}
		if (!a.expectFirstSha.empty() && firstSha != a.expectFirstSha)
		{
			std::fputs("AsioProbe: first-period hash differs from --expect-first-sha256\n", stderr);
			result = 3;
		}
		if (!a.expectInputSha.empty() && inputSha != a.expectInputSha)
		{
			std::fputs("AsioProbe: input hash differs from --expect-input-sha256\n", stderr);
			result = 3;
		}
		if (staticWrapper != nullptr && static_cast<long>(stats.late[0] + stats.late[1]) > a.maxLate)
		{
			std::fprintf(stderr, "AsioProbe: %llu late blocks exceed --max-late %ld\n",
				static_cast<unsigned long long>(stats.late[0] + stats.late[1]), a.maxLate);
			result = result == 0 ? 4 : result;
		}
		return result;
	}

	struct LatencyCapture
	{
		LatencyCapture(std::wstring endpoint, unsigned clickFrames, double asioSampleRate, size_t capacity)
			: endpointGuid(std::move(endpoint)), clickIntervalFrames(clickFrames), asioRate(asioSampleRate), onsetCapacity(capacity)
		{
			onsets100ns.reserve(capacity);
		}

		~LatencyCapture()
		{
			if (thread.joinable())
			{
				if (stopEvent)
					SetEvent(stopEvent.get());
				thread.join();
			}
		}

		bool start()
		{
			stopEvent.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
			readyEvent.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
			failedEvent.reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
			if (!stopEvent || !readyEvent || !failedEvent)
			{
				error = HRESULT_FROM_WIN32(GetLastError());
				failure = L"event creation";
				return false;
			}
			thread = std::thread(&LatencyCapture::run, this);
			WaitForSingleObject(readyEvent.get(), INFINITE);
			const bool ready = started.load(std::memory_order_acquire);
			if (!ready && thread.joinable())
				thread.join();
			return ready;
		}

		void stop()
		{
			if (stopEvent)
				SetEvent(stopEvent.get());
			if (thread.joinable())
				thread.join();
		}

		void printFailure() const
		{
			if (FAILED(error))
				std::fwprintf(stderr, L"AsioProbe: latency capture %s failed with 0x%08x\n",
					failure.c_str(), static_cast<unsigned>(error));
		}

		std::wstring endpointGuid;
		unsigned clickIntervalFrames = 0;
		double asioRate = 0.0;
		size_t onsetCapacity = 0;
		std::vector<int64_t> onsets100ns;
		unsigned captureRate = 0;
		uint64_t discontinuities = 0;
		size_t onsetOverflow = 0;
		HRESULT error = S_OK;
		std::wstring failure;
		std::atomic<bool> started{false};
		winutil::UniqueHandle stopEvent;
		winutil::UniqueHandle readyEvent;
		winutil::UniqueHandle failedEvent;
		std::thread thread;

	private:
		void fail(const wchar_t* operation, HRESULT result)
		{
			failure = operation;
			error = FAILED(result) ? result : E_FAIL;
			SetEvent(readyEvent.get());
			SetEvent(failedEvent.get());
		}

		static bool isFloat32(const WAVEFORMATEX* format)
		{
			if (format == nullptr || format->wBitsPerSample != 32 || format->nChannels == 0
				|| format->nBlockAlign != format->nChannels * sizeof(float))
				return false;
			if (format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
				return true;
			if (format->wFormatTag != WAVE_FORMAT_EXTENSIBLE || format->cbSize < 22)
				return false;
			const WAVEFORMATEXTENSIBLE* extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
			return extensible->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
		}

		void run()
		{
			const winutil::ComApartment apartment(COINIT_MULTITHREADED);
			if (!apartment.isUsable())
			{
				fail(L"CoInitializeEx", apartment.status());
				return;
			}
			ComPtr<IMMDeviceEnumerator> enumerator;
			HRESULT hr = probesupport::wasapi::createEnumerator(enumerator);
			if (FAILED(hr) || !enumerator)
			{
				fail(L"device enumerator", hr);
				return;
			}
			ComPtr<IMMDevice> device;
			const std::wstring deviceId = eapo::asio::wasapi::endpointId(true, endpointGuid);
			hr = probesupport::wasapi::endpointById(enumerator.get(), deviceId, device);
			if (FAILED(hr) || !device)
			{
				fail(L"capture endpoint", hr);
				return;
			}
			ComPtr<IAudioClient> client;
			hr = probesupport::wasapi::activateAudioClient(device.get(), client);
			if (FAILED(hr) || !client)
			{
				fail(L"IAudioClient activation", hr);
				return;
			}
			winutil::CoTaskMem<WAVEFORMATEX> mix;
			hr = client->GetMixFormat(mix.put());
			if (FAILED(hr) || !mix)
			{
				fail(L"GetMixFormat", hr);
				return;
			}
			if (!isFloat32(mix.get()))
			{
				fail(L"mix format is not float32", AUDCLNT_E_UNSUPPORTED_FORMAT);
				return;
			}
			captureRate = mix->nSamplesPerSec;
			winutil::UniqueHandle captureEvent(CreateEventW(nullptr, FALSE, FALSE, nullptr));
			if (!captureEvent)
			{
				fail(L"capture event creation", HRESULT_FROM_WIN32(GetLastError()));
				return;
			}
			hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
				0, 0, mix.get(), nullptr);
			if (FAILED(hr))
			{
				fail(L"Initialize", hr);
				return;
			}
			hr = client->SetEventHandle(captureEvent.get());
			if (FAILED(hr))
			{
				fail(L"SetEventHandle", hr);
				return;
			}
			ComPtr<IAudioCaptureClient> capture;
			hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(capture.put()));
			if (FAILED(hr) || !capture)
			{
				fail(L"GetService(IAudioCaptureClient)", hr);
				return;
			}
			DWORD taskIndex = 0;
			HANDLE task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
			hr = client->Start();
			if (FAILED(hr))
			{
				if (task != nullptr)
					AvRevertMmThreadCharacteristics(task);
				fail(L"Start", hr);
				return;
			}
			started.store(true, std::memory_order_release);
			SetEvent(readyEvent.get());

			const uint64_t lowFramesNeeded = (std::max)(UINT64_C(1), static_cast<uint64_t>(std::llround(
				static_cast<double>(clickIntervalFrames) * captureRate / ((std::max)(asioRate, 1.0) * 4.0))));
			uint64_t lowFrames = 0;
			bool running = true;
			HANDLE waits[] = {stopEvent.get(), captureEvent.get()};
			while (running)
			{
				const DWORD wait = WaitForMultipleObjects(2, waits, FALSE, 200);
				if (wait == WAIT_OBJECT_0)
					break;
				if (wait == WAIT_FAILED)
				{
					fail(L"capture event wait", HRESULT_FROM_WIN32(GetLastError()));
					break;
				}
				if (wait == WAIT_TIMEOUT)
					continue;
				UINT32 packetFrames = 0;
				hr = capture->GetNextPacketSize(&packetFrames);
				if (FAILED(hr))
				{
					fail(L"GetNextPacketSize", hr);
					break;
				}
				while (packetFrames > 0)
				{
					BYTE* data = nullptr;
					UINT32 frames = 0;
					DWORD flags = 0;
					UINT64 devicePosition = 0, qpcPosition = 0;
					hr = capture->GetBuffer(&data, &frames, &flags, &devicePosition, &qpcPosition);
					if (FAILED(hr))
					{
						fail(L"GetBuffer", hr);
						running = false;
						break;
					}
					if ((flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0)
						discontinuities++;
					const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
					const float* samples = reinterpret_cast<const float*>(data);
					for (UINT32 frame = 0; frame < frames; frame++)
					{
						const float sample = silent ? 0.0f : samples[static_cast<size_t>(frame) * mix->nChannels];
						const float magnitude = std::fabs(sample);
						if (magnitude >= 0.1f)
						{
							if (lowFrames >= lowFramesNeeded)
							{
								const int64_t onset = static_cast<int64_t>(qpcPosition)
									+ static_cast<int64_t>(std::llround(static_cast<double>(frame) * 10000000.0 / captureRate));
								if (onsets100ns.size() < onsetCapacity)
									onsets100ns.push_back(onset);
								else
									onsetOverflow++;
							}
							lowFrames = 0;
						}
						else if (magnitude < 0.05f)
						{
							if (lowFrames < lowFramesNeeded)
								lowFrames++;
						}
						else
						{
							lowFrames = 0;
						}
					}
					hr = capture->ReleaseBuffer(frames);
					if (FAILED(hr))
					{
						fail(L"ReleaseBuffer", hr);
						running = false;
						break;
					}
					hr = capture->GetNextPacketSize(&packetFrames);
					if (FAILED(hr))
					{
						fail(L"GetNextPacketSize", hr);
						running = false;
						break;
					}
				}
			}
			client->Stop();
			if (task != nullptr)
				AvRevertMmThreadCharacteristics(task);
		}
	};

	struct EmittedClick
	{
		uint64_t click = 0;
		uint64_t frame = 0;
		int64_t time100ns = 0;
	};

	int64_t qpcTo100ns(int64_t qpc, int64_t frequency)
	{
		if (frequency <= 0)
			return 0;
		const int64_t seconds = qpc / frequency;
		const int64_t remainder = qpc % frequency;
		return seconds * 10000000LL
			+ (remainder * 10000000LL + frequency / 2) / frequency;
	}

	std::vector<EmittedClick> emittedClicks(const asiotest::HostStub& host, long bufferFrames,
		unsigned clickIntervalFrames, double rate)
	{
		std::vector<EmittedClick> result;
		if (bufferFrames <= 0 || clickIntervalFrames == 0 || rate <= 0.0 || host.qpcFrequency() <= 0)
			return result;
		const std::vector<asiotest::HostStub::SwitchLogEntry>& log = host.switchLog();
		const size_t logCount = (std::min)(host.switchLogCount(), log.size());
		if (logCount == 0)
			return result;
		const uint64_t lastFrame = log[logCount - 1].firstFrame + static_cast<uint64_t>(bufferFrames);
		result.reserve(static_cast<size_t>(lastFrame / clickIntervalFrames));
		size_t entry = 0;
		for (uint64_t click = 1; click <= (UINT64_MAX / clickIntervalFrames); click++)
		{
			const uint64_t frame = click * clickIntervalFrames;
			if (frame >= lastFrame)
				break;
			while (entry < logCount && frame >= log[entry].firstFrame + static_cast<uint64_t>(bufferFrames))
				entry++;
			if (entry >= logCount)
				break;
			if (frame < log[entry].firstFrame)
				continue;
			const uint64_t offset = frame - log[entry].firstFrame;
			const int64_t time100ns = qpcTo100ns(log[entry].qpc, host.qpcFrequency())
				+ static_cast<int64_t>(std::llround(static_cast<double>(offset) * 10000000.0 / rate));
			result.push_back({click, frame, time100ns});
		}
		return result;
	}

	bool writeLatencyCsv(const std::wstring& path, const std::vector<EmittedClick>& clicks,
		const asiotest::LatencyMatch& match)
	{
		if (path.empty())
			return true;
		std::ofstream csv(path);
		if (!csv)
		{
			std::fwprintf(stderr, L"AsioProbe: cannot open latency CSV %s\n", path.c_str());
			return false;
		}
		csv << "click,emitFrame,emit100ns,capture100ns,latencyUs\n";
		for (size_t i = 0; i < clicks.size(); i++)
		{
			csv << clicks[i].click << ',' << clicks[i].frame << ',' << clicks[i].time100ns << ',';
			if (i < match.latency100ns.size() && match.latency100ns[i] != INT64_MIN)
			{
				csv << clicks[i].time100ns + match.latency100ns[i] << ','
					<< static_cast<double>(match.latency100ns[i]) / 10.0;
			}
			else
			{
				csv << ',';
			}
			csv << '\n';
		}
		if (!csv)
		{
			std::fwprintf(stderr, L"AsioProbe: could not finish latency CSV %s\n", path.c_str());
			return false;
		}
		return true;
	}

	int runRealStream(const Arguments& a, IASIO* wrapper, AsioWrapper* staticWrapper)
	{
		long inputs = 0, outputs = 0;
		asiotest::HostStub::Options hostOptions;
		hostOptions.outputSeed = a.tone || a.sineHz > 0.0 ? a.hostSeed : 0;
		hostOptions.outputScale = a.sineHz > 0.0 ? 0.5f : 0.05f;
		hostOptions.sineHz = a.sineHz;
		hostOptions.callOutputReady = a.callOutputReady;
		hostOptions.proAudioCallback = true;
		if (wrapper->init(nullptr) == ASIOFalse)
		{
			char message[124] = {};
			wrapper->getErrorMessage(message);
			std::fprintf(stderr, "AsioProbe: init failed: %s\n", message);
			return 2;
		}
		wrapper->getChannels(&inputs, &outputs);
		// A DAW sets the rate before it asks for channel types or buffers; so
		// does the probe when --rate was given (the sample type may follow).
		if (a.rateGiven)
		{
			double current = 0.0;
			wrapper->getSampleRate(&current);
			if (current != a.rate)
			{
				if (wrapper->canSampleRate(a.rate) != ASE_OK || wrapper->setSampleRate(a.rate) != ASE_OK)
					std::fprintf(stderr, "AsioProbe: the target refused %.0f Hz; staying at %.0f\n", a.rate, current);
			}
		}
		ASIOChannelInfo info = {};
		info.channel = 0;
		info.isInput = outputs > 0 ? ASIOFalse : ASIOTrue;
		wrapper->getChannelInfo(&info);
		if (a.float64Samples && info.type != ASIOSTFloat64LSB)
		{
			std::fprintf(stderr, "AsioProbe: --float64-samples was given but the wrapper reports sample type %ld\n", info.type);
			return 2;
		}
		hostOptions.sampleType = info.type;
		long minSize = 0, maxSize = 0, preferred = 0, granularity = 0;
		wrapper->getBufferSize(&minSize, &maxSize, &preferred, &granularity);
		const long frames = a.frames > 0 && a.frames >= minSize && a.frames <= maxSize ? a.frames : preferred;
		double rate = 0.0;
		wrapper->getSampleRate(&rate);
		std::printf("target channels in=%ld out=%ld buffer=%ld (min %ld max %ld preferred %ld) rate=%.0f type=%ld\n",
			inputs, outputs, frames, minSize, maxSize, preferred, rate, info.type);
		printLoopback(a, outputs);
		// The names an application lists (#575: REW reads a UMIK's model there).
		for (const bool input : {true, false})
		{
			if ((input ? inputs : outputs) <= 0)
				continue;
			ASIOChannelInfo named = {};
			named.channel = 0;
			named.isInput = input ? ASIOTrue : ASIOFalse;
			if (wrapper->getChannelInfo(&named) == ASE_OK)
				std::printf("target first %s channel name=\"%s\"\n", input ? "input" : "output", named.name);
		}
		hostOptions.sampleRate = rate > 0.0 ? rate : 48000.0;
		const bool measureLatency = !a.latencyCapture.empty();
		const unsigned clickIntervalFrames = measureLatency
			? static_cast<unsigned>(std::llround(hostOptions.sampleRate * a.clickIntervalMs / 1000.0)) : 0;
		if (measureLatency)
		{
			hostOptions.clickIntervalFrames = clickIntervalFrames;
			// A driver on its own timer may run a little fast; a full log
			// would drop the last clicks and bias the last minute, so it
			// holds 1 % more than the nominal count.
			const double expectedSwitches = a.seconds * hostOptions.sampleRate / (std::max)(frames, 1L);
			hostOptions.switchLogCapacity = static_cast<size_t>(std::ceil(expectedSwitches * 1.01)) + 64;
		}

		asiotest::HostStub host(hostOptions);
		host.openChannels(measureLatency ? 0 : inputs, outputs);
		ASIOError error = host.createBuffers(wrapper, frames);
		if (error != ASE_OK)
		{
			char message[124] = {};
			wrapper->getErrorMessage(message);
			std::fprintf(stderr, "AsioProbe: createBuffers failed with %ld: %s\n", error, message);
			return 2;
		}
		long inputLatency = 0, outputLatency = 0;
		wrapper->getLatencies(&inputLatency, &outputLatency);
		std::printf("latency input=%ld output=%ld frames\n", inputLatency, outputLatency);
		// The gate waits for this line before it measures; with stdout in a
		// file the CRT would otherwise hold it until exit.
		std::fflush(stdout);
		std::unique_ptr<LatencyCapture> capture;
		if (measureLatency)
		{
			const size_t onsetCapacity = static_cast<size_t>(std::ceil(a.seconds * 1000.0 / a.clickIntervalMs)) * 2 + 64;
			capture = std::make_unique<LatencyCapture>(a.latencyCapture, clickIntervalFrames,
				hostOptions.sampleRate, onsetCapacity);
			if (!capture->start())
			{
				capture->printFailure();
				wrapper->disposeBuffers();
				return 2;
			}
		}
		error = wrapper->start();
		if (error != ASE_OK)
		{
			char message[124] = {};
			wrapper->getErrorMessage(message);
			std::fprintf(stderr, "AsioProbe: start failed with %ld: %s\n", error, message);
			if (capture != nullptr)
				capture->stop();
			wrapper->disposeBuffers();
			return 2;
		}
		bool restartFailed = false;
		if (capture != nullptr)
			WaitForSingleObject(capture->failedEvent.get(), static_cast<DWORD>(a.seconds * 1000.0));
		else if (a.followerTraceMs > 0 && traceTarget != nullptr)
		{
			// What the follower did and when: the counters are the stream
			// thread's, read here without a lock, which a trace can afford.
			// A measurement program starts the stream once per measurement;
			// --follower-starts does the same on one driver.
			const DWORD total = static_cast<DWORD>(a.seconds * 1000.0);
			for (long run = 1; run <= a.followerStarts; run++)
			{
				if (run > 1)
				{
					wrapper->stop();
					Sleep(500);
					if (wrapper->start() != ASE_OK)
					{
						std::fprintf(stderr, "AsioProbe: start %ld failed\n", run);
						restartFailed = true;
						break;
					}
				}
				std::printf("follower-start %ld\n", run);
				const DWORD started = GetTickCount();
				for (;;)
				{
					const DWORD elapsed = GetTickCount() - started;
					const eapo::asio::WasapiExclusiveTarget::Counters c = traceTarget->counters();
					std::printf("follower-trace ms %lu settled=%s level %llu target %llu held %llu drops %llu repeats %llu underruns %llu slow-events %llu arrival %llu late %llu\n",
						static_cast<unsigned long>(elapsed), c.followerSettled ? "yes" : "no",
						static_cast<unsigned long long>(c.followerSettledLevel),
						static_cast<unsigned long long>(c.followerTargetFrames), static_cast<unsigned long long>(c.followerHeldFrames),
						static_cast<unsigned long long>(c.driftDroppedFrames), static_cast<unsigned long long>(c.driftRepeatedFrames),
						static_cast<unsigned long long>(c.inputUnderruns), static_cast<unsigned long long>(c.slowEvents),
						static_cast<unsigned long long>(c.followerArrivalFrames), static_cast<unsigned long long>(c.followerLateFrames));
					if (elapsed >= total)
						break;
					Sleep((std::min)(static_cast<DWORD>(a.followerTraceMs), total - elapsed));
				}
			}
		}
		else
			Sleep(static_cast<DWORD>(a.seconds * 1000.0));
		wrapper->stop();
		if (capture != nullptr)
			capture->stop();
		StreamStats stats;
		if (staticWrapper != nullptr)
			stats = staticWrapper->stats();

		int result = host.switches() > 0 && !restartFailed ? 0 : 2;
		if (capture != nullptr)
		{
			if (FAILED(capture->error))
			{
				capture->printFailure();
				result = 2;
			}
			const std::vector<EmittedClick> clicks = emittedClicks(host, frames, clickIntervalFrames, hostOptions.sampleRate);
			std::vector<int64_t> emitted100ns;
			emitted100ns.reserve(clicks.size());
			for (const EmittedClick& click : clicks)
				emitted100ns.push_back(click.time100ns);
			const int64_t window100ns = static_cast<int64_t>(a.clickIntervalMs) * 10000;
			const asiotest::LatencyMatch match = asiotest::matchClicks(emitted100ns, capture->onsets100ns, window100ns);
			const asiotest::LatencySummary summary = asiotest::summarize(emitted100ns, match, 500.0);
			std::printf("latency-loopback: asio-rate %.0f capture-rate %u interval-ms %u emitted %zu matched %zu missing %zu extra %zu discontinuities %llu switch-log-overflow %zu onset-overflow %zu\n",
				hostOptions.sampleRate, capture->captureRate, a.clickIntervalMs, clicks.size(), match.matched,
				match.missing, match.extra, static_cast<unsigned long long>(capture->discontinuities),
				host.switchLogOverflow(), capture->onsetOverflow);
			std::printf("latency-loopback: ms min %.3f median %.3f max %.3f mean %.3f stdev %.3f\n",
				summary.minUs / 1000.0, summary.medianUs / 1000.0, summary.maxUs / 1000.0,
				summary.meanUs / 1000.0, summary.stdevUs / 1000.0);
			std::printf("latency-loopback: ms first-minute %.3f last-minute %.3f drift-per-minute %.3f steps %zu largest-step %.3f\n",
				summary.firstMinuteMeanUs / 1000.0, summary.lastMinuteMeanUs / 1000.0,
				summary.slopeUsPerMinute / 1000.0, summary.steps, summary.largestStepUs / 1000.0);
			if (!writeLatencyCsv(a.latencyCsv, clicks, match))
				result = 2;
			if (match.matched == 0 && result == 0)
				result = 5;
		}
		printProfile(staticWrapper);
		wrapper->disposeBuffers();

		std::printf("switches %lu (time-info %lu) reset-requests %lu\n", host.switches(), host.timeInfoSwitches(), host.resetRequests());
		if (staticWrapper != nullptr)
		{
			std::printf("blocks out=%llu in=%llu late out=%llu in=%llu gone out=%llu in=%llu stale=%u\n",
				static_cast<unsigned long long>(stats.blocks[0]), static_cast<unsigned long long>(stats.blocks[1]),
				static_cast<unsigned long long>(stats.late[0]), static_cast<unsigned long long>(stats.late[1]),
				static_cast<unsigned long long>(stats.gone[0]), static_cast<unsigned long long>(stats.gone[1]), stats.staleBlocks);
			std::printf("process-us max out=%u in=%u last out=%u in=%u\n",
				stats.maxProcessUs[0], stats.maxProcessUs[1], stats.lastProcessUs[0], stats.lastProcessUs[1]);
			if (static_cast<long>(stats.late[0] + stats.late[1]) > a.maxLate && result == 0)
				result = 4;
		}
		return result;
	}
}

int wmain(int argc, wchar_t** argv)
{
	Arguments a;
	if (!parse(argc, argv, a))
	{
		usage();
		return 1;
	}
	Logging::set(stderr, false, false, false);
	// First, so every COM pointer below is released before CoUninitialize.
	const winutil::ComApartment apartment(COINIT_APARTMENTTHREADED);

	Module targetModule, wrapperModule;
	ComPtr<IASIO> target;
	ComPtr<IFakeAsioControl> control;
	std::wstring targetClsid = CLSID_FakeAsioText;
	const bool realDriver = a.target.starts_with(L"clsid:");
	const bool wasapiTarget = a.target.starts_with(L"wasapi:");
	const bool dllDriver = a.target.starts_with(L"dll:") && !a.targetDllClsid.empty();
	// A target with a device behind it: no fake control, no pump, timed run.
	const bool liveTarget = realDriver || wasapiTarget || dllDriver;
	eapo::asio::WasapiExclusiveTarget* wasapi = nullptr;
	if (a.target == L"fake")
	{
		*target.put() = new FakeAsioDriver();
	}
	else if (a.target.starts_with(L"dll:"))
	{
		CLSID clsid = CLSID_FakeAsio;
		if (dllDriver)
		{
			targetClsid = a.targetDllClsid;
			if (FAILED(CLSIDFromString(targetClsid.c_str(), &clsid)))
			{
				std::fwprintf(stderr, L"AsioProbe: %s is not a CLSID\n", targetClsid.c_str());
				return 2;
			}
		}
		target = loadFromDll(a.target.substr(4), clsid, targetModule);
	}
	else if (realDriver)
	{
		targetClsid = a.target.substr(6);
		target = loadRealDriver(targetClsid);
	}
	else if (wasapiTarget)
	{
		// wasapi:{playback guid}[,{recording guid}]; either side may be
		// left empty. The Device: line sees the playback GUID (or the
		// recording one when there is no playback side).
		const std::wstring spec = a.target.substr(7);
		const size_t comma = spec.find(L',');
		const std::wstring renderGuid = comma == std::wstring::npos ? spec : spec.substr(0, comma);
		const std::wstring captureGuid = comma == std::wstring::npos ? std::wstring() : spec.substr(comma + 1);
		targetClsid = renderGuid.empty() ? captureGuid : renderGuid;
		wasapi = new eapo::asio::WasapiExclusiveTarget(renderGuid, captureGuid, a.inputReserve);
		traceTarget = wasapi;
		*target.put() = wasapi;      // wasapi stays a non-owning alias for the counters
	}
	else
	{
		usage();
		return 1;
	}
	if (!target)
		return 2;

	if (!liveTarget)
	{
		if (FAILED(target->QueryInterface(IID_IFakeAsioControl, reinterpret_cast<void**>(control.put()))))
		{
			std::fputs("AsioProbe: the target is not the fake driver\n", stderr);
			return 2;
		}
		FakeAsioConfig config;
		config.sampleRate = a.rate;
		config.preferredSize = a.frames;
		config.minSize = a.frames < 32 ? a.frames : 32;
		config.maxSize = a.frames > 1024 ? a.frames : 1024;
		config.inputChannels = a.inputs;
		config.outputChannels = a.outputs;
		config.sampleType = a.sampleType;
		config.seed = a.seed;
		config.fullPrecision = 1;
		control->configure(&config);
	}

	StreamOptions options;
	options.processInput = a.processInput;
	options.processOutput = a.processOutput;
	options.float64Samples = a.float64Samples;
	options.inputReserve = a.inputReserve;
	options.loopback = a.loopback;
	options.mode = a.mode == L"pipelined" ? Mode::Pipelined : Mode::Sync;
	options.configPath = a.config;
	options.deadlineUs = a.deadlineUs;
	options.daemonEndpoint = a.endpoint;
	options.daemonExePath = a.daemonExe;
	options.lingerMs = 2000;

	ComPtr<IASIO> wrapper;
	AsioWrapper* staticWrapper = nullptr;     // non-owning alias of wrapper when it is the linked-in one
	if (a.wrapper == L"static")
	{
		std::unique_ptr<IStreamProcessor> processor;
		if (a.processor == L"inproc")
			processor = std::make_unique<eapo::asio::InProcProcessor>();
		else if (a.processor == L"passthrough")
			processor = std::make_unique<eapo::asio::PassthroughProcessor>();
		else if (a.processor == L"daemon-thread")
		{
			// Served the way EqualizerAPOHost serves (MMCSS Pro Audio), fake
			// target or not: a normal-priority serving
			// thread is preempted for milliseconds on a busy machine, which
			// the pipelined mode reports as late blocks the product would not
			// have.
			processor = std::make_unique<eapo::asio::DaemonProcessor>(
				std::make_unique<eapo::asio::ThreadHostLink>(true, static_cast<uint32_t>(a.traceSlowUs)));
		}
		else if (a.processor == L"daemon")
			processor = std::make_unique<eapo::asio::DaemonProcessor>(std::make_unique<eapo::asio::Win32HostLink>());
		else
		{
			usage();
			return 1;
		}
		staticWrapper = new AsioWrapper(target, probeWrapperClsid, targetClsid, options, std::move(processor));
		*wrapper.put() = staticWrapper;
	}
	else if (a.wrapper.starts_with(L"dll:"))
	{
		wrapper = wrapThroughDll(a.wrapper.substr(4), target, targetClsid, a, wrapperModule);
	}
	else if (a.wrapper == L"none")
	{
		wrapper = target;
	}
	else
	{
		usage();
		return 1;
	}
	if (!wrapper)
		return 2;

	int result;
	if (liveTarget)
		result = runRealStream(a, wrapper, staticWrapper);
	else
		result = runFakeStream(a, target, wrapper, control, staticWrapper);
	if (wasapi != nullptr)
	{
		const eapo::asio::WasapiExclusiveTarget::Counters counters = wasapi->counters();
		std::printf("wasapi periods %llu input-underruns %llu capture-missing %llu capture-repeated %llu capture-discontinuities %llu output-misses %llu slow-events %llu event-interval avg %llu us max %llu us service max %llu us bridge %llu"
			" follower=%s settled=%s target=%llu held=%llu drift-drops=%llu drift-repeats=%llu\n",
			static_cast<unsigned long long>(counters.periods), static_cast<unsigned long long>(counters.inputUnderruns),
			static_cast<unsigned long long>(counters.captureMissingFrames), static_cast<unsigned long long>(counters.captureRepeatedFrames),
			static_cast<unsigned long long>(counters.captureDiscontinuities),
			static_cast<unsigned long long>(counters.outputMisses), static_cast<unsigned long long>(counters.slowEvents),
			static_cast<unsigned long long>(counters.eventIntervalAvgUs), static_cast<unsigned long long>(counters.eventIntervalMaxUs),
			static_cast<unsigned long long>(counters.serviceMaxUs), static_cast<unsigned long long>(counters.bridge),
			counters.follower ? "on" : "off", counters.followerSettled ? "yes" : "no",
			static_cast<unsigned long long>(counters.followerTargetFrames), static_cast<unsigned long long>(counters.followerHeldFrames),
			static_cast<unsigned long long>(counters.driftDroppedFrames), static_cast<unsigned long long>(counters.driftRepeatedFrames));
	}

	std::printf("AsioProbe exit %d\n", result);
	return result;
}
