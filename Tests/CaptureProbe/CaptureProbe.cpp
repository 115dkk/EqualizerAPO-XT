/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	CaptureProbe: measures what a recording application receives from a
	capture endpoint. It plays a sine into a playback endpoint (a virtual
	cable's input side) and, at the same time, records from a capture
	endpoint (the cable's output side) through the same WASAPI shared-mode
	path every recording app uses - so the audio engine builds the capture
	endpoint's APO chain for the stream, and whatever that chain does to the
	signal shows up in the numbers. With an EQ APO on the capture endpoint
	and a config that says "Preamp: -20 dB", the tone must arrive 20 dB down;
	without the APO, at unity.

	The stream category (--category communications) and raw mode (--raw)
	select the signal processing mode the engine picks for the stream, which
	is how voice-chat apps differ from a plain recorder. Each capture result
	also reports the time spent activating, initializing and starting the
	capture client, plus the wait for its first packet.

	The --watch-render-opens mode repeatedly opens and closes a silent shared
	render stream. It records slow cycles with wall-clock timestamps so a
	capture open that blocks the process loader lock can be matched to render
	opens delayed at the same time. --stop-file ends the watch early once a
	file appears, for a caller that cannot tell in advance how long its opens
	will take. This mode uses no capture endpoint and exits
	0 when at least one cycle ran, or 1 when none ran.

	The --tail-timeline mode records a short burst and the tail that follows
	after its render stream stops. It can restart that stream or keep a
	second zero, silent or dithered render stream running during the capture.

	Exit codes: 0 measured (or within --expect-gain-db), 1 usage or a failed
	call, 2 the measured gain missed the expectation.
*/

#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "platform/windows/ComPtr.h"
#include "Tests/ProbeSupport/CommandLine.h"
#include "Tests/ProbeSupport/JsonLine.h"
#include "Tests/ProbeSupport/ToneMeter.h"
#include "Tests/ProbeSupport/WasapiEndpoint.h"

using winutil::ComApartment;
using winutil::ComPtr;

namespace
{

enum class TailScenario
{
	None,
	Alone,
	Restart,
	HoldZeros,
	HoldSilent,
	HoldDither
};

struct Options
{
	std::wstring renderName;
	std::wstring captureName;
	std::wstring renderId;
	std::wstring captureId;
	double seconds = 2.0;
	double settle = 0.7;
	double tone = 1000.0;
	double amplitude = 0.5;
	int category = -1;
	std::wstring categoryName = L"default";
	bool raw = false;
	bool json = false;
	bool list = false;
	bool noRender = false;
	bool watchRenderOpensSet = false;
	double watchRenderOpens = 0.0;
	std::wstring stopFile;          // --watch-render-opens ends early once this file exists
	TailScenario tailScenario = TailScenario::None;
	std::wstring tailScenarioName;
	double tailSeconds = 8.0;
	int burstMs = 50;
	int leadMs = 0;
	double restartAfter = 3.0;
	bool restartAfterSet = false;
	std::wstring wavPath;
	std::wstring burstRawPath;      // --tail-timeline plays these interleaved float32 frames instead of the sine burst
	bool renderExclusive = false;
	bool captureExclusive = false;
	std::wstring period;            // "", "default", "min" or a frame count: the playback stream's engine period
	bool holdDefault = false;       // hold a silent default-period playback stream open before --period opens
	bool haveExpectation = false;
	double expectGainDb = 0.0;
	double toleranceDb = 1.0;
};

void usage()
{
	fwprintf(stderr,
		L"CaptureProbe [--render <name-substring>|--render-id <id>|--no-render]\n"
		L"             [--capture <name-substring>|--capture-id <id>] [options]\n"
		L"  --list                    print the active endpoints and exit\n"
		L"  --watch-render-opens S    repeatedly open the selected render endpoint for S seconds; exit 0 if a cycle ran\n"
		L"  --stop-file PATH          with --watch-render-opens: stop as soon as PATH exists\n"
		L"  --tail-timeline SCENARIO  alone|restart|hold-zeros|hold-silent|hold-dither\n"
		L"  --tail-seconds S          record after stop for S seconds (8.0)\n"
		L"  --burst-ms N              burst length in milliseconds (50)\n"
		L"  --lead-ms N               zero lead before the burst in milliseconds (0)\n"
		L"  --restart-after S         restart the stopped stream after S seconds (3.0)\n"
		L"  --wav PATH                write tail-timeline capture as 32-bit float WAV\n"
		L"  --burst-raw PATH          tail-timeline: play this file (interleaved float32, mix channel count, no header) as the burst\n"
		L"  --render-exclusive        tail-timeline: open the playback endpoint in exclusive mode\n"
		L"  --capture-exclusive       tail-timeline: open the recording endpoint in exclusive mode\n"
		L"  --seconds S --settle S    measure S seconds after S seconds of settling (2.0, 0.7)\n"
		L"  --tone Hz --amp A         the sine played into the playback endpoint (1000, 0.5)\n"
		L"  --category NAME           other|communications|speech|media|game-chat (stream category)\n"
		L"  --raw                     ask for the raw signal processing mode\n"
		L"  --period min|default|N    open the playback stream through IAudioClient3 at that engine period (frames)\n"
		L"  --hold-default            first hold a silent playback stream at the default period, then open --period\n"
		L"  --expect-gain-db X [--tolerance-db Y]  exit 2 unless tone gain is X +- Y\n"
		L"  --json                    one JSON line on stdout\n"
		L"Without --render/--capture the default endpoints are used, except in --tail-timeline.\n"
		L"Exit 3: the deadline cut the window short (the reading is still printed).\n");
}

bool parse(int argc, wchar_t** argv, Options& o)
{
	probesupport::CommandLine commandLine;
	TCLAP::CmdLine& parser = commandLine.parser();
	TCLAP::MultiArg<std::string> renderArg("", "render", "", false, "value", parser);
	TCLAP::MultiArg<std::string> renderIdArg("", "render-id", "", false, "value", parser);
	TCLAP::MultiSwitchArg noRenderArg("", "no-render", "", parser);
	TCLAP::MultiArg<std::string> watchArg("", "watch-render-opens", "", false, "value", parser);
	TCLAP::MultiArg<std::string> stopFileArg("", "stop-file", "", false, "value", parser);
	TCLAP::MultiArg<std::string> tailTimelineArg("", "tail-timeline", "", false, "value", parser);
	TCLAP::MultiArg<std::string> tailSecondsArg("", "tail-seconds", "", false, "value", parser);
	TCLAP::MultiArg<std::string> burstMsArg("", "burst-ms", "", false, "value", parser);
	TCLAP::MultiArg<std::string> leadMsArg("", "lead-ms", "", false, "value", parser);
	TCLAP::MultiArg<std::string> restartAfterArg("", "restart-after", "", false, "value", parser);
	TCLAP::MultiArg<std::string> wavArg("", "wav", "", false, "value", parser);
	TCLAP::MultiArg<std::string> burstRawArg("", "burst-raw", "", false, "value", parser);
	TCLAP::MultiSwitchArg renderExclusiveArg("", "render-exclusive", "", parser);
	TCLAP::MultiSwitchArg captureExclusiveArg("", "capture-exclusive", "", parser);
	TCLAP::MultiArg<std::string> captureArg("", "capture", "", false, "value", parser);
	TCLAP::MultiArg<std::string> captureIdArg("", "capture-id", "", false, "value", parser);
	TCLAP::MultiArg<std::string> secondsArg("", "seconds", "", false, "value", parser);
	TCLAP::MultiArg<std::string> settleArg("", "settle", "", false, "value", parser);
	TCLAP::MultiArg<std::string> toneArg("", "tone", "", false, "value", parser);
	TCLAP::MultiArg<std::string> amplitudeArg("", "amp", "", false, "value", parser);
	TCLAP::MultiArg<std::string> categoryArg("", "category", "", false, "value", parser);
	TCLAP::MultiSwitchArg rawArg("", "raw", "", parser);
	TCLAP::MultiArg<std::string> periodArg("", "period", "", false, "value", parser);
	TCLAP::MultiSwitchArg holdDefaultArg("", "hold-default", "", parser);
	TCLAP::MultiArg<std::string> expectationArg("", "expect-gain-db", "", false, "value", parser);
	TCLAP::MultiArg<std::string> toleranceArg("", "tolerance-db", "", false, "value", parser);
	TCLAP::MultiSwitchArg jsonArg("", "json", "", parser);
	TCLAP::MultiSwitchArg listArg("", "list", "", parser);
	if (!commandLine.parse(argc, argv))
	{
		const std::wstring& bad = commandLine.badArgument();
		fwprintf(stderr, L"unknown or incomplete argument: %s\n", bad.empty() ? argv[argc - 1] : bad.c_str());
		return false;
	}

	if (renderArg.isSet())
		o.renderName = probesupport::lastWide(renderArg);
	if (renderIdArg.isSet())
		o.renderId = probesupport::lastWide(renderIdArg);
	o.noRender = noRenderArg.getValue() != 0;
	if (watchArg.isSet())
	{
		o.watchRenderOpensSet = true;
		o.watchRenderOpens = _wtof(probesupport::lastWide(watchArg).c_str());
	}
	if (stopFileArg.isSet())
		o.stopFile = probesupport::lastWide(stopFileArg);
	if (tailTimelineArg.isSet())
	{
		o.tailScenarioName = probesupport::lastWide(tailTimelineArg);
		if (o.tailScenarioName == L"alone")
			o.tailScenario = TailScenario::Alone;
		else if (o.tailScenarioName == L"restart")
			o.tailScenario = TailScenario::Restart;
		else if (o.tailScenarioName == L"hold-zeros")
			o.tailScenario = TailScenario::HoldZeros;
		else if (o.tailScenarioName == L"hold-silent")
			o.tailScenario = TailScenario::HoldSilent;
		else if (o.tailScenarioName == L"hold-dither")
			o.tailScenario = TailScenario::HoldDither;
		else
		{
			fwprintf(stderr, L"unknown tail-timeline scenario: %s\n", o.tailScenarioName.c_str());
			return false;
		}
	}
	if (tailSecondsArg.isSet())
		o.tailSeconds = _wtof(probesupport::lastWide(tailSecondsArg).c_str());
	if (burstMsArg.isSet())
		o.burstMs = _wtoi(probesupport::lastWide(burstMsArg).c_str());
	if (leadMsArg.isSet())
		o.leadMs = _wtoi(probesupport::lastWide(leadMsArg).c_str());
	if (restartAfterArg.isSet())
	{
		o.restartAfterSet = true;
		o.restartAfter = _wtof(probesupport::lastWide(restartAfterArg).c_str());
	}
	if (wavArg.isSet())
		o.wavPath = probesupport::lastWide(wavArg);
	if (burstRawArg.isSet())
		o.burstRawPath = probesupport::lastWide(burstRawArg);
	o.renderExclusive = renderExclusiveArg.getValue() != 0;
	o.captureExclusive = captureExclusiveArg.getValue() != 0;
	if (captureArg.isSet())
		o.captureName = probesupport::lastWide(captureArg);
	if (captureIdArg.isSet())
		o.captureId = probesupport::lastWide(captureIdArg);
	if (secondsArg.isSet())
		o.seconds = _wtof(probesupport::lastWide(secondsArg).c_str());
	if (settleArg.isSet())
		o.settle = _wtof(probesupport::lastWide(settleArg).c_str());
	if (toneArg.isSet())
		o.tone = _wtof(probesupport::lastWide(toneArg).c_str());
	if (amplitudeArg.isSet())
		o.amplitude = _wtof(probesupport::lastWide(amplitudeArg).c_str());
	for (const std::string& categoryText : categoryArg.getValue())
	{
		const std::wstring category = probesupport::utf16(categoryText);
		o.categoryName = category;
		if (category == L"other")
			o.category = AudioCategory_Other;
		else if (category == L"communications")
			o.category = AudioCategory_Communications;
		else if (category == L"speech")
			o.category = AudioCategory_Speech;
		else if (category == L"media")
			o.category = AudioCategory_Media;
		else if (category == L"game-chat")
			o.category = AudioCategory_GameChat;
		else
		{
			fwprintf(stderr, L"unknown category: %s\n", category.c_str());
			return false;
		}
	}
	o.raw = rawArg.getValue() != 0;
	if (periodArg.isSet())
		o.period = probesupport::lastWide(periodArg);
	o.holdDefault = holdDefaultArg.getValue() != 0;
	if (expectationArg.isSet())
	{
		o.haveExpectation = true;
		o.expectGainDb = _wtof(probesupport::lastWide(expectationArg).c_str());
	}
	if (toleranceArg.isSet())
		o.toleranceDb = _wtof(probesupport::lastWide(toleranceArg).c_str());
	o.json = jsonArg.getValue() != 0;
	o.list = listArg.getValue() != 0;
	if (o.tailScenario != TailScenario::None && !o.list)
	{
		if (o.wavPath.empty())
		{
			fwprintf(stderr, L"--wav is required with --tail-timeline\n");
			return false;
		}
		if (o.renderName.empty() && o.renderId.empty())
		{
			fwprintf(stderr, L"--render or --render-id is required with --tail-timeline\n");
			return false;
		}
		if (o.captureName.empty() && o.captureId.empty())
		{
			fwprintf(stderr, L"--capture or --capture-id is required with --tail-timeline\n");
			return false;
		}
		if (o.noRender)
		{
			fwprintf(stderr, L"--no-render cannot be used with --tail-timeline\n");
			return false;
		}
		if (o.leadMs < 0 || o.leadMs > 10000)
		{
			fwprintf(stderr, L"--lead-ms must be between 0 and 10000\n");
			return false;
		}
		if (!(o.tailSeconds > 0.0) || !std::isfinite(o.tailSeconds) || o.burstMs <= 0
			|| !(o.restartAfter >= 0.0) || !std::isfinite(o.restartAfter)
			|| !(o.tone > 0.0) || !std::isfinite(o.tone) || !std::isfinite(o.amplitude))
		{
			fwprintf(stderr, L"invalid --tail-timeline duration, tone or amplitude\n");
			return false;
		}
		if (o.restartAfterSet && o.tailScenario != TailScenario::Restart)
		{
			fwprintf(stderr, L"--restart-after is only valid with --tail-timeline restart\n");
			return false;
		}
		if (o.watchRenderOpensSet)
		{
			fwprintf(stderr, L"--watch-render-opens cannot be used with --tail-timeline\n");
			return false;
		}
	}
	if (!o.burstRawPath.empty() && o.tailScenario == TailScenario::None)
	{
		fwprintf(stderr, L"--burst-raw is only valid with --tail-timeline\n");
		return false;
	}
	if (o.renderExclusive && o.tailScenario == TailScenario::None)
	{
		fwprintf(stderr, L"--render-exclusive is only valid with --tail-timeline\n");
		return false;
	}
	if (o.captureExclusive && o.tailScenario == TailScenario::None)
	{
		fwprintf(stderr, L"--capture-exclusive is only valid with --tail-timeline\n");
		return false;
	}
	return o.seconds > 0.0 && o.settle >= 0.0 && (!o.watchRenderOpensSet || o.watchRenderOpens > 0.0);
}

double elapsedMs(const LARGE_INTEGER& start, const LARGE_INTEGER& end)
{
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	return 1000.0 * static_cast<double>(end.QuadPart - start.QuadPart) / static_cast<double>(frequency.QuadPart);
}

long long unixMs()
{
	FILETIME fileTime;
	GetSystemTimePreciseAsFileTime(&fileTime);
	ULARGE_INTEGER ticks;
	ticks.LowPart = fileTime.dwLowDateTime;
	ticks.HighPart = fileTime.dwHighDateTime;
	return static_cast<long long>(ticks.QuadPart / 10000ULL - 11644473600000ULL);
}

void listEndpoints(IMMDeviceEnumerator* enumerator)
{
	for (const probesupport::wasapi::Endpoint& endpoint : probesupport::wasapi::activeEndpoints(enumerator))
		printf("%s\t%ls\t%ls\n", endpoint.flow == eRender ? "render " : "capture", endpoint.id.c_str(), endpoint.name.c_str());
}

// A float32 stream format at the endpoint's mix rate and channel count.
// Asked for with AUTOCONVERTPCM, so the engine converts if the mix format
// is something else; shared-mode mix formats are float32 anyway.
WAVEFORMATEXTENSIBLE floatFormatLike(const WAVEFORMATEX* mix)
{
	WAVEFORMATEXTENSIBLE fmt = {};
	fmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
	fmt.Format.nChannels = mix->nChannels;
	fmt.Format.nSamplesPerSec = mix->nSamplesPerSec;
	fmt.Format.wBitsPerSample = 32;
	fmt.Format.nBlockAlign = (WORD)(fmt.Format.nChannels * 4);
	fmt.Format.nAvgBytesPerSec = fmt.Format.nSamplesPerSec * fmt.Format.nBlockAlign;
	fmt.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
	fmt.Samples.wValidBitsPerSample = 32;
	if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
		fmt.dwChannelMask = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask;
	else
		fmt.dwChannelMask = mix->nChannels == 1 ? SPEAKER_FRONT_CENTER : (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
	fmt.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
	return fmt;
}

struct OpenCycle
{
	long long startUnixMs = 0;
	double elapsedMs = 0.0;
	HRESULT hr = S_OK;
};

OpenCycle openRenderCycle(IMMDevice* device)
{
	OpenCycle cycle;
	cycle.startUnixMs = unixMs();
	LARGE_INTEGER start, end;
	QueryPerformanceCounter(&start);
	{
		ComPtr<IAudioClient> client;
		WAVEFORMATEX* mix = nullptr;
		cycle.hr = probesupport::wasapi::activateAudioClient(device, client, CLSCTX_ALL);
		if (SUCCEEDED(cycle.hr))
			cycle.hr = client->GetMixFormat(&mix);
		if (SUCCEEDED(cycle.hr))
		{
			const WAVEFORMATEXTENSIBLE fmt = floatFormatLike(mix);
			cycle.hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
				AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
				2000000, 0, &fmt.Format, nullptr);
		}
		if (SUCCEEDED(cycle.hr))
			cycle.hr = client->Start();
		if (SUCCEEDED(cycle.hr))
			cycle.hr = client->Stop();
		if (mix)
			CoTaskMemFree(mix);
	}
	QueryPerformanceCounter(&end);
	cycle.elapsedMs = elapsedMs(start, end);
	return cycle;
}

int watchRenderOpens(IMMDevice* device, const std::wstring& label, double seconds, const std::wstring& stopFile)
{
	const long long startedUnixMs = unixMs();
	LARGE_INTEGER watchStart, now;
	QueryPerformanceCounter(&watchStart);
	std::vector<OpenCycle> cycles;
	while (true)
	{
		QueryPerformanceCounter(&now);
		if (elapsedMs(watchStart, now) >= seconds * 1000.0)
			break;
		// The caller does not know in advance how long its opens will take (a
		// plugin may load for seconds or for tens of seconds), so it gives a
		// generous S and ends the watch by creating this file.
		if (!stopFile.empty() && GetFileAttributesW(stopFile.c_str()) != INVALID_FILE_ATTRIBUTES)
			break;
		OpenCycle cycle = openRenderCycle(device);
		cycles.push_back(cycle);
		if (FAILED(cycle.hr))
			fwprintf(stderr, L"render open cycle failed: 0x%08X\n", static_cast<unsigned>(cycle.hr));
		Sleep(100);
	}
	const long long endedUnixMs = unixMs();
	if (cycles.empty())
	{
		probesupport::JsonLine line;
		line.append("{\"watch\":\"%s\",\"startedUnixMs\":%lld,\"endedUnixMs\":%lld,\"cycles\":0,\"failed\":0,\"medianMs\":0.0,\"worstMs\":0.0,\"worstAtUnixMs\":0,\"slow\":[]}",
			probesupport::jsonEscape(label).c_str(), startedUnixMs, endedUnixMs);
		line.write();
		return 1;
	}

	std::vector<double> durations;
	durations.reserve(cycles.size());
	int failed = 0;
	const OpenCycle* worst = cycles.data();
	for (const OpenCycle& cycle : cycles)
	{
		durations.push_back(cycle.elapsedMs);
		if (FAILED(cycle.hr))
			failed++;
		if (cycle.elapsedMs > worst->elapsedMs)
			worst = &cycle;
	}
	std::sort(durations.begin(), durations.end());
	const size_t middle = durations.size() / 2;
	const double median = durations.size() % 2 != 0
		? durations[middle]
		: (durations[middle - 1] + durations[middle]) / 2.0;

	probesupport::JsonLine line;
	line.append("{\"watch\":\"%s\",\"startedUnixMs\":%lld,\"endedUnixMs\":%lld,\"cycles\":%zu,\"failed\":%d,\"medianMs\":%.1f,\"worstMs\":%.1f,\"worstAtUnixMs\":%lld,\"slow\":[",
		probesupport::jsonEscape(label).c_str(), startedUnixMs, endedUnixMs, cycles.size(), failed, median, worst->elapsedMs, worst->startUnixMs);
	int slowCount = 0;
	for (const OpenCycle& cycle : cycles)
	{
		if (cycle.elapsedMs > 250.0 && slowCount < 200)
		{
			line.append("%s[%lld,%.1f]", slowCount == 0 ? "" : ",", cycle.startUnixMs, cycle.elapsedMs);
			slowCount++;
		}
	}
	line.append("]}");
	line.write();
	return 0;
}

struct RenderJob
{
	IMMDevice* device = nullptr;
	double tone = 1000.0;
	double amplitude = 0.5;
	std::atomic<bool> stop{false};
	std::atomic<bool> started{false};
	HRESULT hr = S_OK;
	std::wstring failure;
	unsigned rate = 0;
	unsigned channels = 0;
	std::wstring periodRequest;     // "", "default", "min" or frames (Options::period)
	bool holdDefault = false;
	unsigned defaultPeriod = 0;     // GetSharedModeEnginePeriod for the stream format, in frames
	unsigned minPeriod = 0;
	unsigned maxPeriod = 0;
	unsigned requestedPeriod = 0;   // what InitializeSharedAudioStream was asked for; 0 = plain Initialize
	unsigned enginePeriod = 0;      // GetCurrentSharedModeEnginePeriod once the tone stream runs
	unsigned holdEnginePeriod = 0;  // the same while only the held default-period stream ran
};

unsigned currentEnginePeriod(IAudioClient* client)
{
	ComPtr<IAudioClient3> client3;
	if (FAILED(client->QueryInterface(__uuidof(IAudioClient3), reinterpret_cast<void**>(client3.put()))))
		return 0;
	WAVEFORMATEX* format = nullptr;
	UINT32 period = 0;
	if (FAILED(client3->GetCurrentSharedModeEnginePeriod(&format, &period)))
		return 0;
	if (format)
		CoTaskMemFree(format);
	return period;
}

// A silent playback stream at the engine's default period, held open so
// that a small-period stream opened afterwards makes the engine switch a
// running graph instead of building a fresh one: the case a post-mix APO
// locked at the default frame count has to survive.
struct HeldStream
{
	ComPtr<IAudioClient> client;
	ComPtr<IAudioRenderClient> render;
	UINT32 bufferFrames = 0;

	bool open(IMMDevice* device, const WAVEFORMATEXTENSIBLE& fmt, HRESULT& hr, std::wstring& failure)
	{
		hr = probesupport::wasapi::activateAudioClient(device, client, CLSCTX_ALL);
		if (FAILED(hr))
		{
			failure = L"Activate(hold)";
			return false;
		}
		hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
			AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
			2000000, 0, &fmt.Format, nullptr);
		if (FAILED(hr))
		{
			failure = L"Initialize(hold)";
			return false;
		}
		hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(render.put()));
		if (FAILED(hr))
		{
			failure = L"GetService(hold)";
			return false;
		}
		client->GetBufferSize(&bufferFrames);
		topUp();
		hr = client->Start();
		if (FAILED(hr))
		{
			failure = L"Start(hold)";
			return false;
		}
		return true;
	}

	void topUp()
	{
		if (!render)
			return;
		UINT32 padding = 0;
		if (FAILED(client->GetCurrentPadding(&padding)) || padding >= bufferFrames)
			return;
		BYTE* data = nullptr;
		if (SUCCEEDED(render->GetBuffer(bufferFrames - padding, &data)))
			render->ReleaseBuffer(bufferFrames - padding, AUDCLNT_BUFFERFLAGS_SILENT);
	}

	void stop()
	{
		if (client)
			client->Stop();
	}
};

void renderThread(RenderJob* job)
{
	const ComApartment apartment(COINIT_MULTITHREADED);
	HRESULT hr = apartment.status();
	if (FAILED(hr))
	{
		job->hr = hr;
		job->failure = L"CoInitializeEx";
		job->started = true;
		return;
	}
	{
		ComPtr<IAudioClient> client;
		ComPtr<IAudioRenderClient> render;
		WAVEFORMATEX* mix = nullptr;
		auto fail = [&](const wchar_t* what, HRESULT code) {
			job->hr = code;
			job->failure = what;
			job->started = true;
		};
		hr = probesupport::wasapi::activateAudioClient(job->device, client, CLSCTX_ALL);
		if (FAILED(hr))
		{
			fail(L"Activate(render)", hr);
			return;
		}
		hr = client->GetMixFormat(&mix);
		if (FAILED(hr))
		{
			fail(L"GetMixFormat(render)", hr);
			return;
		}
		WAVEFORMATEXTENSIBLE fmt = floatFormatLike(mix);
		CoTaskMemFree(mix);
		job->rate = fmt.Format.nSamplesPerSec;
		job->channels = fmt.Format.nChannels;

		HeldStream held;
		if (job->holdDefault)
		{
			std::wstring what;
			if (!held.open(job->device, fmt, hr, what))
			{
				fail(what.c_str(), hr);
				return;
			}
			job->holdEnginePeriod = currentEnginePeriod(held.client.get());
		}

		HANDLE event = nullptr;
		if (!job->periodRequest.empty())
		{
			ComPtr<IAudioClient3> client3;
			hr = client->QueryInterface(__uuidof(IAudioClient3), reinterpret_cast<void**>(client3.put()));
			if (FAILED(hr))
			{
				fail(L"QueryInterface(IAudioClient3)", hr);
				held.stop();
				return;
			}
			UINT32 defaultPeriod = 0, fundamental = 0, minPeriod = 0, maxPeriod = 0;
			hr = client3->GetSharedModeEnginePeriod(&fmt.Format, &defaultPeriod, &fundamental, &minPeriod, &maxPeriod);
			if (FAILED(hr))
			{
				fail(L"GetSharedModeEnginePeriod", hr);
				held.stop();
				return;
			}
			job->defaultPeriod = defaultPeriod;
			job->minPeriod = minPeriod;
			job->maxPeriod = maxPeriod;
			UINT32 want = defaultPeriod;
			if (job->periodRequest == L"min")
				want = minPeriod;
			else if (job->periodRequest != L"default")
			{
				want = (UINT32)_wtoi(job->periodRequest.c_str());
				if (want < minPeriod)
					want = minPeriod;
				if (want > maxPeriod)
					want = maxPeriod;
				if (fundamental > 1)
					want = ((want + fundamental - 1) / fundamental) * fundamental;
			}
			event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
			hr = client3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, want, &fmt.Format, nullptr);
			if (FAILED(hr))
			{
				fail(hr == AUDCLNT_E_ENGINE_PERIODICITY_LOCKED
					? L"InitializeSharedAudioStream (another stream holds the engine at a different period)"
					: L"InitializeSharedAudioStream", hr);
				CloseHandle(event);
				held.stop();
				return;
			}
			job->requestedPeriod = want;
			client->SetEventHandle(event);
		}
		else
		{
			hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
				AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
				2000000, 0, &fmt.Format, nullptr);
			if (FAILED(hr))
			{
				fail(L"Initialize(render)", hr);
				held.stop();
				return;
			}
		}
		UINT32 bufferFrames = 0;
		client->GetBufferSize(&bufferFrames);
		hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(render.put()));
		if (FAILED(hr))
		{
			fail(L"GetService(IAudioRenderClient)", hr);
			if (event)
				CloseHandle(event);
			held.stop();
			return;
		}

		uint64_t sampleIndex = 0;
		auto fill = [&](UINT32 frames) {
			BYTE* data = nullptr;
			if (FAILED(render->GetBuffer(frames, &data)))
				return false;
			float* samples = reinterpret_cast<float*>(data);
			probesupport::fillInterleavedSine(samples, frames, job->channels, sampleIndex,
				job->rate, job->tone, job->amplitude);
			render->ReleaseBuffer(frames, 0);
			return true;
		};

		// A small period leaves a few milliseconds per wake-up; the tone
		// thread must not lose them to a busy runner.
		if (event)
			SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
		fill(bufferFrames);
		hr = client->Start();
		if (FAILED(hr))
		{
			fail(L"Start(render)", hr);
			if (event)
				CloseHandle(event);
			held.stop();
			return;
		}
		job->enginePeriod = currentEnginePeriod(client.get());
		job->started = true;
		while (!job->stop)
		{
			if (event)
				WaitForSingleObject(event, 1000);
			else
				Sleep(5);
			UINT32 padding = 0;
			if (FAILED(client->GetCurrentPadding(&padding)))
				break;
			const UINT32 available = bufferFrames - padding;
			if (available > 0 && !fill(available))
				break;
			held.topUp();
		}
		client->Stop();
		held.stop();
		if (event)
			CloseHandle(event);
	}
}

bool isFloat32Format(const WAVEFORMATEX* format)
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

long long queryQpc100ns()
{
	LARGE_INTEGER counter, frequency;
	QueryPerformanceCounter(&counter);
	QueryPerformanceFrequency(&frequency);
	return static_cast<long long>(std::llround(static_cast<long double>(counter.QuadPart) * 10000000.0L
		/ static_cast<long double>(frequency.QuadPart)));
}

class OwnedHandle
{
public:
	OwnedHandle() = default;
	~OwnedHandle()
	{
		reset();
	}

	OwnedHandle(const OwnedHandle&) = delete;
	OwnedHandle& operator=(const OwnedHandle&) = delete;

	HANDLE get() const
	{
		return handle;
	}

	HRESULT create(bool manualReset = false)
	{
		reset();
		handle = CreateEventW(nullptr, manualReset ? TRUE : FALSE, FALSE, nullptr);
		return handle != nullptr ? S_OK : HRESULT_FROM_WIN32(GetLastError());
	}

	void reset()
	{
		if (handle != nullptr)
		{
			CloseHandle(handle);
			handle = nullptr;
		}
	}

private:
	HANDLE handle = nullptr;
};

struct AsyncFailure
{
	HRESULT hr = S_OK;
	std::wstring operation;
	std::atomic<bool> failed{false};

	void set(const wchar_t* what, HRESULT result)
	{
		if (failed.load(std::memory_order_relaxed))
			return;
		operation = what;
		hr = FAILED(result) ? result : E_FAIL;
		failed.store(true, std::memory_order_release);
	}
};

struct CapturePacketStamp
{
	unsigned long long frame = 0;
	unsigned long long qpc100ns = 0;
};

const PROPERTYKEY keyAudioEngineDeviceFormat = {
	{0xf19f064d, 0x082c, 0x4e27, {0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c}}, 0};

struct ExclusivePcmFormat
{
	WAVEFORMATEXTENSIBLE wave = {};
	unsigned containerBits = 0;
	unsigned validBits = 0;

	WAVEFORMATEX* get()
	{
		return &wave.Format;
	}

	const WAVEFORMATEX* get() const
	{
		return &wave.Format;
	}

	unsigned bytesPerSample() const
	{
		return containerBits / 8;
	}

	std::wstring description() const
	{
		wchar_t text[80] = {};
		swprintf_s(text, L"PCM %u/%u %lu %uch", containerBits, validBits,
			wave.Format.nSamplesPerSec, static_cast<unsigned>(wave.Format.nChannels));
		return text;
	}
};

void setExclusiveOperation(std::wstring& operation, const wchar_t* action, const wchar_t* side)
{
	operation = action;
	operation += side;
	operation += L")";
}

HRESULT readExclusivePcmFormat(IMMDevice* device, const wchar_t* side,
	ExclusivePcmFormat& format, std::wstring& operation)
{
	ComPtr<IPropertyStore> store;
	HRESULT hr = device->OpenPropertyStore(STGM_READ, store.put());
	if (FAILED(hr))
	{
		setExclusiveOperation(operation, L"OpenPropertyStore(device format, exclusive ", side);
		return hr;
	}
	winutil::PropVariant value;
	hr = store->GetValue(keyAudioEngineDeviceFormat, &value);
	if (FAILED(hr))
	{
		setExclusiveOperation(operation, L"GetValue(PKEY_AudioEngine_DeviceFormat, exclusive ", side);
		return hr;
	}
	if (value->vt != VT_BLOB || value->blob.pBlobData == nullptr
		|| value->blob.cbSize < sizeof(WAVEFORMATEX))
	{
		setExclusiveOperation(operation, L"PKEY_AudioEngine_DeviceFormat(VT_BLOB required, exclusive ", side);
		return E_INVALIDARG;
	}

	WAVEFORMATEX header = {};
	std::memcpy(&header, value->blob.pBlobData, sizeof(header));
	unsigned validBits = header.wBitsPerSample;
	if (header.wFormatTag == WAVE_FORMAT_EXTENSIBLE)
	{
		if (header.cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)
			|| value->blob.cbSize < sizeof(WAVEFORMATEXTENSIBLE))
		{
			setExclusiveOperation(operation, L"PKEY_AudioEngine_DeviceFormat(valid extensible PCM required, exclusive ", side);
			return E_INVALIDARG;
		}
		WAVEFORMATEXTENSIBLE extensible = {};
		std::memcpy(&extensible, value->blob.pBlobData, sizeof(extensible));
		if (extensible.SubFormat != KSDATAFORMAT_SUBTYPE_PCM)
		{
			setExclusiveOperation(operation, L"PKEY_AudioEngine_DeviceFormat(integer PCM required, exclusive ", side);
			return AUDCLNT_E_UNSUPPORTED_FORMAT;
		}
		validBits = extensible.Samples.wValidBitsPerSample;
		format.wave = extensible;
		format.wave.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
	}
	else if (header.wFormatTag == WAVE_FORMAT_PCM)
	{
		format.wave.Format = header;
	}
	else
	{
		setExclusiveOperation(operation, L"PKEY_AudioEngine_DeviceFormat(integer PCM required, exclusive ", side);
		return AUDCLNT_E_UNSUPPORTED_FORMAT;
	}

	const bool supportedContainer = header.wBitsPerSample == 16 || header.wBitsPerSample == 24
		|| header.wBitsPerSample == 32;
	const uint32_t frameBytes = static_cast<uint32_t>(header.nChannels) * (header.wBitsPerSample / 8);
	if (!supportedContainer || validBits == 0 || validBits > header.wBitsPerSample
		|| header.nChannels == 0 || header.nSamplesPerSec == 0
		|| frameBytes > (std::numeric_limits<WORD>::max)() || header.nBlockAlign != frameBytes)
	{
		setExclusiveOperation(operation, L"PKEY_AudioEngine_DeviceFormat(16/24/32-bit PCM required, exclusive ", side);
		return AUDCLNT_E_UNSUPPORTED_FORMAT;
	}
	format.containerBits = header.wBitsPerSample;
	format.validBits = validBits;
	return S_OK;
}

HRESULT initializeExclusiveEventStream(IMMDevice* device, const wchar_t* side,
	const ExclusivePcmFormat& format, ComPtr<IAudioClient>& client, UINT32& bufferFrames,
	std::wstring& operation)
{
	HRESULT hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, format.get(), nullptr);
	if (hr != S_OK)
	{
		setExclusiveOperation(operation, L"IsFormatSupported(exclusive ", side);
		return FAILED(hr) ? hr : AUDCLNT_E_UNSUPPORTED_FORMAT;
	}
	REFERENCE_TIME defaultPeriod = 0;
	REFERENCE_TIME minimumPeriod = 0;
	hr = client->GetDevicePeriod(&defaultPeriod, &minimumPeriod);
	if (FAILED(hr))
	{
		setExclusiveOperation(operation, L"GetDevicePeriod(exclusive ", side);
		return hr;
	}
	hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
		defaultPeriod, defaultPeriod, format.get(), nullptr);
	if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED)
	{
		hr = client->GetBufferSize(&bufferFrames);
		if (FAILED(hr))
		{
			setExclusiveOperation(operation, L"GetBufferSize(aligned exclusive ", side);
			return hr;
		}
		const REFERENCE_TIME alignedDuration = static_cast<REFERENCE_TIME>(
			10000000.0 * bufferFrames / format.get()->nSamplesPerSec + 0.5);
		client.reset();
		hr = probesupport::wasapi::activateAudioClient(device, client, CLSCTX_ALL);
		if (FAILED(hr))
		{
			setExclusiveOperation(operation, L"Activate(aligned exclusive ", side);
			return hr;
		}
		hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
			alignedDuration, alignedDuration, format.get(), nullptr);
	}
	if (FAILED(hr))
	{
		setExclusiveOperation(operation, L"Initialize(exclusive ", side);
		return hr;
	}
	hr = client->GetBufferSize(&bufferFrames);
	if (FAILED(hr))
	{
		setExclusiveOperation(operation, L"GetBufferSize(exclusive ", side);
		return hr;
	}
	return S_OK;
}

int64_t quantizePcm(float sample, unsigned validBits)
{
	const int64_t limit = INT64_C(1) << (validBits - 1);
	const int64_t rounded = std::llround(static_cast<double>(sample) * std::ldexp(1.0, validBits - 1));
	return (std::clamp)(rounded, -limit, limit - 1);
}

void writePcmSample(BYTE* destination, const ExclusivePcmFormat& format, float sample)
{
	const int64_t value = quantizePcm(sample, format.validBits);
	if (format.containerBits == 16)
	{
		const int16_t stored = static_cast<int16_t>(value);
		std::memcpy(destination, &stored, sizeof(stored));
	}
	else if (format.containerBits == 24)
	{
		const uint32_t stored = static_cast<uint32_t>(static_cast<int32_t>(value));
		destination[0] = static_cast<BYTE>(stored);
		destination[1] = static_cast<BYTE>(stored >> 8);
		destination[2] = static_cast<BYTE>(stored >> 16);
	}
	else
	{
		const uint32_t stored = static_cast<uint32_t>(static_cast<int32_t>(value)) << (32 - format.validBits);
		std::memcpy(destination, &stored, sizeof(stored));
	}
}

float readPcmSample(const BYTE* source, const ExclusivePcmFormat& format)
{
	int32_t value = 0;
	if (format.containerBits == 16)
	{
		int16_t stored = 0;
		std::memcpy(&stored, source, sizeof(stored));
		value = stored;
	}
	else if (format.containerBits == 24)
	{
		const uint32_t stored = static_cast<uint32_t>(source[0])
			| (static_cast<uint32_t>(source[1]) << 8)
			| (static_cast<uint32_t>(source[2]) << 16);
		value = static_cast<int32_t>((stored & 0x800000u) != 0 ? stored | 0xff000000u : stored);
	}
	else
	{
		std::memcpy(&value, source, sizeof(value));
		value >>= 32 - format.validBits;
	}
	return static_cast<float>(static_cast<double>(value) / std::ldexp(1.0, format.validBits - 1));
}

struct TailCaptureJob
{
	IMMDevice* device = nullptr;
	OwnedHandle readyEvent;
	OwnedHandle stopEvent;
	std::atomic<bool> started{false};
	AsyncFailure failure;
	unsigned rate = 0;
	unsigned channels = 0;
	bool exclusive = false;
	UINT32 bufferFrames = 0;
	std::wstring formatDescription;
	unsigned long long discontinuities = 0;
	std::vector<float> samples;
	std::vector<CapturePacketStamp> packets;

	HRESULT prepare(std::wstring& operation)
	{
		HRESULT hr = readyEvent.create();
		if (FAILED(hr))
		{
			operation = L"CreateEvent(capture ready)";
			return hr;
		}
		hr = stopEvent.create(true);
		if (FAILED(hr))
		{
			operation = L"CreateEvent(capture stop)";
			return hr;
		}
		return S_OK;
	}

	void requestStop()
	{
		SetEvent(stopEvent.get());
	}

	void fail(const wchar_t* operation, HRESULT hr)
	{
		failure.set(operation, hr);
		SetEvent(readyEvent.get());
	}

	void run()
	{
		const ComApartment apartment(COINIT_MULTITHREADED);
		if (!apartment.isUsable())
		{
			fail(L"CoInitializeEx(capture)", apartment.status());
			return;
		}

		ComPtr<IAudioClient> client;
		HRESULT hr = probesupport::wasapi::activateAudioClient(device, client, CLSCTX_ALL);
		if (FAILED(hr))
		{
			fail(L"Activate(capture)", hr);
			return;
		}
		winutil::CoTaskMem<WAVEFORMATEX> mix;
		ExclusivePcmFormat exclusiveFormat;
		std::wstring exclusiveOperation;
		if (exclusive)
		{
			hr = readExclusivePcmFormat(device, L"capture", exclusiveFormat, exclusiveOperation);
			if (FAILED(hr))
			{
				fail(exclusiveOperation.c_str(), hr);
				return;
			}
			rate = exclusiveFormat.get()->nSamplesPerSec;
			channels = exclusiveFormat.get()->nChannels;
			formatDescription = exclusiveFormat.description();
		}
		else
		{
			hr = client->GetMixFormat(mix.put());
			if (FAILED(hr))
			{
				fail(L"GetMixFormat(capture)", hr);
				return;
			}
			if (!isFloat32Format(mix.get()))
			{
				fail(L"GetMixFormat(capture, float32 required)", AUDCLNT_E_UNSUPPORTED_FORMAT);
				return;
			}
			rate = mix->nSamplesPerSec;
			channels = mix->nChannels;
		}

		OwnedHandle captureEvent;
		hr = captureEvent.create();
		if (FAILED(hr))
		{
			fail(L"CreateEvent(capture samples)", hr);
			return;
		}
		if (exclusive)
		{
			hr = initializeExclusiveEventStream(device, L"capture", exclusiveFormat, client,
				bufferFrames, exclusiveOperation);
			if (FAILED(hr))
			{
				fail(exclusiveOperation.c_str(), hr);
				return;
			}
		}
		else
		{
			hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
				0, 0, mix.get(), nullptr);
			if (FAILED(hr))
			{
				fail(L"Initialize(capture)", hr);
				return;
			}
		}
		hr = client->SetEventHandle(captureEvent.get());
		if (FAILED(hr))
		{
			fail(L"SetEventHandle(capture)", hr);
			return;
		}
		ComPtr<IAudioCaptureClient> capture;
		hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(capture.put()));
		if (FAILED(hr))
		{
			fail(L"GetService(IAudioCaptureClient)", hr);
			return;
		}
		hr = client->Start();
		if (FAILED(hr))
		{
			fail(L"Start(capture)", hr);
			return;
		}
		started.store(true, std::memory_order_release);
		SetEvent(readyEvent.get());

		bool running = true;
		HANDLE waits[] = {stopEvent.get(), captureEvent.get()};
		while (running)
		{
			const DWORD wait = WaitForMultipleObjects(2, waits, FALSE, 200);
			const bool stopAfterPackets = wait == WAIT_OBJECT_0;
			if (wait == WAIT_FAILED)
			{
				fail(L"WaitForMultipleObjects(capture)", HRESULT_FROM_WIN32(GetLastError()));
				break;
			}
			if (!stopAfterPackets && wait != WAIT_OBJECT_0 + 1 && wait != WAIT_TIMEOUT)
			{
				fail(L"WaitForMultipleObjects(capture)", E_FAIL);
				break;
			}
			if (wait == WAIT_TIMEOUT)
				continue;

			UINT32 packetFrames = 0;
			hr = capture->GetNextPacketSize(&packetFrames);
			if (FAILED(hr))
			{
				fail(L"GetNextPacketSize(capture)", hr);
				break;
			}
			while (packetFrames > 0)
			{
				BYTE* data = nullptr;
				UINT32 frames = 0;
				DWORD flags = 0;
				UINT64 devicePosition = 0;
				UINT64 qpcPosition = 0;
				hr = capture->GetBuffer(&data, &frames, &flags, &devicePosition, &qpcPosition);
				if (FAILED(hr))
				{
					fail(L"GetBuffer(capture)", hr);
					running = false;
					break;
				}
				packets.push_back({static_cast<unsigned long long>(samples.size() / channels), qpcPosition});
				if ((flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0)
					discontinuities++;
				const size_t sampleCount = static_cast<size_t>(frames) * channels;
				const size_t firstSample = samples.size();
				samples.resize(firstSample + sampleCount);
				if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0)
				{
					if (exclusive)
					{
						const unsigned sampleBytes = exclusiveFormat.bytesPerSample();
						for (size_t sample = 0; sample < sampleCount; sample++)
							samples[firstSample + sample] = readPcmSample(data + sample * sampleBytes, exclusiveFormat);
					}
					else
					{
						std::memcpy(samples.data() + firstSample, data, sampleCount * sizeof(float));
					}
				}
				hr = capture->ReleaseBuffer(frames);
				if (FAILED(hr))
				{
					fail(L"ReleaseBuffer(capture)", hr);
					running = false;
					break;
				}
				hr = capture->GetNextPacketSize(&packetFrames);
				if (FAILED(hr))
				{
					fail(L"GetNextPacketSize(capture)", hr);
					running = false;
					break;
				}
			}
			if (stopAfterPackets)
				break;
		}

		hr = client->Stop();
		if (FAILED(hr))
			fail(L"Stop(capture)", hr);
	}
};

struct TailHolderJob
{
	IMMDevice* device = nullptr;
	TailScenario scenario = TailScenario::HoldZeros;
	OwnedHandle readyEvent;
	OwnedHandle stopEvent;
	std::atomic<bool> started{false};
	AsyncFailure failure;
	uint32_t randomState = 0x61C88647u;

	HRESULT prepare(std::wstring& operation)
	{
		HRESULT hr = readyEvent.create();
		if (FAILED(hr))
		{
			operation = L"CreateEvent(holder ready)";
			return hr;
		}
		hr = stopEvent.create(true);
		if (FAILED(hr))
		{
			operation = L"CreateEvent(holder stop)";
			return hr;
		}
		return S_OK;
	}

	void requestStop()
	{
		SetEvent(stopEvent.get());
	}

	void fail(const wchar_t* operation, HRESULT hr)
	{
		failure.set(operation, hr);
		SetEvent(readyEvent.get());
	}

	float uniformDither()
	{
		randomState ^= randomState << 13;
		randomState ^= randomState >> 17;
		randomState ^= randomState << 5;
		const float unit = static_cast<float>(randomState >> 8) / 16777215.0f;
		return (unit * 2.0f - 1.0f) * 1.0e-5f;
	}

	bool fill(IAudioClient* client, IAudioRenderClient* render, UINT32 bufferFrames, unsigned channels)
	{
		UINT32 padding = 0;
		HRESULT hr = client->GetCurrentPadding(&padding);
		if (FAILED(hr))
		{
			fail(L"GetCurrentPadding(holder)", hr);
			return false;
		}
		if (padding >= bufferFrames)
			return true;
		const UINT32 frames = bufferFrames - padding;
		BYTE* data = nullptr;
		hr = render->GetBuffer(frames, &data);
		if (FAILED(hr))
		{
			fail(L"GetBuffer(holder)", hr);
			return false;
		}
		DWORD flags = 0;
		if (scenario == TailScenario::HoldSilent)
		{
			flags = AUDCLNT_BUFFERFLAGS_SILENT;
		}
		else if (scenario == TailScenario::HoldDither)
		{
			float* output = reinterpret_cast<float*>(data);
			const size_t sampleCount = static_cast<size_t>(frames) * channels;
			for (size_t i = 0; i < sampleCount; i++)
				output[i] = uniformDither() + uniformDither();
		}
		else
		{
			std::memset(data, 0, static_cast<size_t>(frames) * channels * sizeof(float));
		}
		hr = render->ReleaseBuffer(frames, flags);
		if (FAILED(hr))
		{
			fail(L"ReleaseBuffer(holder)", hr);
			return false;
		}
		return true;
	}

	void run()
	{
		const ComApartment apartment(COINIT_MULTITHREADED);
		if (!apartment.isUsable())
		{
			fail(L"CoInitializeEx(holder)", apartment.status());
			return;
		}
		ComPtr<IAudioClient> client;
		HRESULT hr = probesupport::wasapi::activateAudioClient(device, client, CLSCTX_ALL);
		if (FAILED(hr))
		{
			fail(L"Activate(holder)", hr);
			return;
		}
		winutil::CoTaskMem<WAVEFORMATEX> mix;
		hr = client->GetMixFormat(mix.put());
		if (FAILED(hr))
		{
			fail(L"GetMixFormat(holder)", hr);
			return;
		}
		if (!isFloat32Format(mix.get()))
		{
			fail(L"GetMixFormat(holder, float32 required)", AUDCLNT_E_UNSUPPORTED_FORMAT);
			return;
		}
		OwnedHandle renderEvent;
		hr = renderEvent.create();
		if (FAILED(hr))
		{
			fail(L"CreateEvent(holder samples)", hr);
			return;
		}
		hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
			0, 0, mix.get(), nullptr);
		if (FAILED(hr))
		{
			fail(L"Initialize(holder)", hr);
			return;
		}
		hr = client->SetEventHandle(renderEvent.get());
		if (FAILED(hr))
		{
			fail(L"SetEventHandle(holder)", hr);
			return;
		}
		UINT32 bufferFrames = 0;
		hr = client->GetBufferSize(&bufferFrames);
		if (FAILED(hr))
		{
			fail(L"GetBufferSize(holder)", hr);
			return;
		}
		ComPtr<IAudioRenderClient> render;
		hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(render.put()));
		if (FAILED(hr))
		{
			fail(L"GetService(IAudioRenderClient holder)", hr);
			return;
		}
		if (!fill(client.get(), render.get(), bufferFrames, mix->nChannels))
			return;
		hr = client->Start();
		if (FAILED(hr))
		{
			fail(L"Start(holder)", hr);
			return;
		}
		started.store(true, std::memory_order_release);
		SetEvent(readyEvent.get());

		HANDLE waits[] = {stopEvent.get(), renderEvent.get()};
		while (true)
		{
			const DWORD wait = WaitForMultipleObjects(2, waits, FALSE, 200);
			if (wait == WAIT_OBJECT_0)
				break;
			if (wait == WAIT_FAILED)
			{
				fail(L"WaitForMultipleObjects(holder)", HRESULT_FROM_WIN32(GetLastError()));
				break;
			}
			if (wait != WAIT_OBJECT_0 + 1 && wait != WAIT_TIMEOUT)
			{
				fail(L"WaitForMultipleObjects(holder)", E_FAIL);
				break;
			}
			if (!fill(client.get(), render.get(), bufferFrames, mix->nChannels))
				break;
		}
		hr = client->Stop();
		if (FAILED(hr))
			fail(L"Stop(holder)", hr);
	}
};

// Reads the --burst-raw file: interleaved 32-bit float frames at the mix
// format's channel count, no header. The capture gate writes exact sample
// values (multiples of one PCM step) to see what the audio engine's
// float-to-PCM conversion does with them.
HRESULT readRawFloatFrames(const std::wstring& path, unsigned channels, std::vector<float>& samples, std::wstring& operation)
{
	FILE* opened = nullptr;
	if (_wfopen_s(&opened, path.c_str(), L"rb") != 0 || opened == nullptr)
	{
		operation = L"open --burst-raw";
		return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
	}
	const std::unique_ptr<FILE, int (*)(FILE*)> file(opened, &fclose);
	if (_fseeki64(file.get(), 0, SEEK_END) != 0)
	{
		operation = L"seek --burst-raw";
		return E_FAIL;
	}
	const long long bytes = _ftelli64(file.get());
	const long long frameBytes = static_cast<long long>(sizeof(float)) * channels;
	if (channels == 0 || bytes <= 0 || bytes % frameBytes != 0 || _fseeki64(file.get(), 0, SEEK_SET) != 0)
	{
		operation = L"--burst-raw size (whole float32 frames at the mix channel count)";
		return E_INVALIDARG;
	}
	samples.resize(static_cast<size_t>(bytes / static_cast<long long>(sizeof(float))));
	if (fread(samples.data(), sizeof(float), samples.size(), file.get()) != samples.size())
	{
		operation = L"read --burst-raw";
		return E_FAIL;
	}
	return S_OK;
}

class TailBurstStream
{
public:
	~TailBurstStream()
	{
		close();
	}

	HRESULT open(IMMDevice* device, const Options& options, std::wstring& operation)
	{
		exclusive = options.renderExclusive;
		HRESULT hr = probesupport::wasapi::activateAudioClient(device, client, CLSCTX_ALL);
		if (FAILED(hr))
		{
			operation = L"Activate(burst)";
			return hr;
		}
		if (exclusive)
		{
			hr = readExclusivePcmFormat(device, L"render", exclusiveFormat, operation);
			if (FAILED(hr))
				return hr;
			rate = exclusiveFormat.get()->nSamplesPerSec;
			channels = exclusiveFormat.get()->nChannels;
			formatDescription = exclusiveFormat.description();
		}
		else
		{
			hr = client->GetMixFormat(mix.put());
			if (FAILED(hr))
			{
				operation = L"GetMixFormat(burst)";
				return hr;
			}
			if (!isFloat32Format(mix.get()))
			{
				operation = L"GetMixFormat(burst, float32 required)";
				return AUDCLNT_E_UNSUPPORTED_FORMAT;
			}
			rate = mix->nSamplesPerSec;
			channels = mix->nChannels;
		}
		tone = options.tone;
		amplitude = options.amplitude;
		leadFrames = static_cast<uint64_t>(std::llround(
			static_cast<double>(rate) * options.leadMs / 1000.0));
		burstFrames = (std::max)(UINT64_C(1), static_cast<uint64_t>(std::llround(
			static_cast<double>(rate) * options.burstMs / 1000.0)));
		if (!options.burstRawPath.empty())
		{
			hr = readRawFloatFrames(options.burstRawPath, channels, rawSamples, operation);
			if (FAILED(hr))
				return hr;
			burstFrames = rawSamples.size() / channels;
		}
		fadeFrames = (std::max)(UINT64_C(1), static_cast<uint64_t>(std::llround(rate * 0.005)));
		const uint64_t trailingFrames = static_cast<uint64_t>(std::llround(rate * 0.2));
		if (leadFrames > (std::numeric_limits<uint64_t>::max)() - burstFrames
			|| leadFrames + burstFrames > (std::numeric_limits<uint64_t>::max)() - trailingFrames)
		{
			operation = L"burst frame count";
			return E_INVALIDARG;
		}
		timelineFrames = leadFrames + burstFrames + trailingFrames;

		hr = renderEvent.create();
		if (FAILED(hr))
		{
			operation = L"CreateEvent(burst samples)";
			return hr;
		}
		if (exclusive)
		{
			hr = initializeExclusiveEventStream(device, L"render", exclusiveFormat, client,
				bufferFrames, operation);
			if (FAILED(hr))
				return hr;
		}
		else
		{
			hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
				0, 0, mix.get(), nullptr);
			if (FAILED(hr))
			{
				operation = L"Initialize(burst)";
				return hr;
			}
		}
		hr = client->SetEventHandle(renderEvent.get());
		if (FAILED(hr))
		{
			operation = L"SetEventHandle(burst)";
			return hr;
		}
		if (!exclusive)
		{
			hr = client->GetBufferSize(&bufferFrames);
			if (FAILED(hr))
			{
				operation = L"GetBufferSize(burst)";
				return hr;
			}
		}
		hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(render.put()));
		if (FAILED(hr))
		{
			operation = L"GetService(IAudioRenderClient burst)";
			return hr;
		}
		return submitTimeline(operation);
	}

	const std::wstring& exclusiveFormatDescription() const
	{
		return formatDescription;
	}

	HRESULT start(long long& eventQpc, std::wstring& operation)
	{
		const long long startQpc = queryQpc100ns();
		const HRESULT hr = client->Start();
		if (FAILED(hr))
		{
			operation = L"Start(burst)";
			return hr;
		}
		eventQpc = startQpc + static_cast<long long>(std::llround(
			static_cast<long double>(leadFrames) * 10000000.0L / rate));
		running = true;
		return S_OK;
	}

	HRESULT submitRemainder(std::wstring& operation)
	{
		const ULONGLONG timelineMs = timelineFrames * 1000 / rate;
		const ULONGLONG deadline = GetTickCount64() + timelineMs + 5000;
		while (submittedFrames < timelineFrames)
		{
			const DWORD wait = WaitForSingleObject(renderEvent.get(), 1000);
			if (wait == WAIT_FAILED)
			{
				operation = L"WaitForSingleObject(burst)";
				return HRESULT_FROM_WIN32(GetLastError());
			}
			HRESULT hr = submitTimeline(operation);
			if (FAILED(hr))
				return hr;
			if (GetTickCount64() >= deadline && submittedFrames < timelineFrames)
			{
				operation = L"submit burst timeline";
				return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
			}
		}
		return S_OK;
	}

	HRESULT drainAndStop(long long& eventQpc, std::wstring& operation)
	{
		if (exclusive)
		{
			const DWORD wait = WaitForSingleObject(renderEvent.get(), 2000);
			if (wait == WAIT_FAILED)
			{
				operation = L"WaitForSingleObject(exclusive burst drain)";
				return HRESULT_FROM_WIN32(GetLastError());
			}
			if (wait != WAIT_OBJECT_0)
			{
				operation = L"wait for exclusive burst drain";
				return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
			}
		}
		else
		{
			const ULONGLONG deadline = GetTickCount64() + 2000;
			while (true)
			{
				UINT32 padding = 0;
				const HRESULT paddingHr = client->GetCurrentPadding(&padding);
				if (FAILED(paddingHr))
				{
					operation = L"GetCurrentPadding(burst drain)";
					return paddingHr;
				}
				if (padding == 0 || GetTickCount64() >= deadline)
					break;
				Sleep(2);
			}
		}
		eventQpc = queryQpc100ns();
		const HRESULT hr = client->Stop();
		if (FAILED(hr))
		{
			operation = L"Stop(burst)";
			return hr;
		}
		running = false;
		return S_OK;
	}

	HRESULT restart(long long& eventQpc, std::wstring& operation)
	{
		if (exclusive)
		{
			const HRESULT fillHr = submitExclusiveZeros(operation);
			if (FAILED(fillHr))
				return fillHr;
			exclusiveRestartReady = false;
		}
		eventQpc = queryQpc100ns();
		const HRESULT hr = client->Start();
		if (FAILED(hr))
		{
			operation = L"Start(burst restart)";
			return hr;
		}
		running = true;
		return S_OK;
	}

	HRESULT topUpZeros(std::wstring& operation)
	{
		if (exclusive)
		{
			if (!exclusiveRestartReady)
				return S_OK;
			const HRESULT hr = submitExclusiveZeros(operation);
			if (SUCCEEDED(hr))
				exclusiveRestartReady = false;
			return hr;
		}
		UINT32 padding = 0;
		HRESULT hr = client->GetCurrentPadding(&padding);
		if (FAILED(hr))
		{
			operation = L"GetCurrentPadding(burst restart)";
			return hr;
		}
		if (padding >= bufferFrames)
			return S_OK;
		const UINT32 frames = bufferFrames - padding;
		BYTE* data = nullptr;
		hr = render->GetBuffer(frames, &data);
		if (FAILED(hr))
		{
			operation = L"GetBuffer(burst restart)";
			return hr;
		}
		std::memset(data, 0, static_cast<size_t>(frames) * channels * sizeof(float));
		hr = render->ReleaseBuffer(frames, 0);
		if (FAILED(hr))
		{
			operation = L"ReleaseBuffer(burst restart)";
			return hr;
		}
		return S_OK;
	}

	HRESULT waitForBuffer(DWORD milliseconds, std::wstring& operation)
	{
		const DWORD wait = WaitForSingleObject(renderEvent.get(), milliseconds);
		if (wait == WAIT_FAILED)
		{
			operation = L"WaitForSingleObject(burst restart)";
			return HRESULT_FROM_WIN32(GetLastError());
		}
		if (exclusive && wait == WAIT_OBJECT_0)
			exclusiveRestartReady = true;
		return S_OK;
	}

	HRESULT stopAtEnd(std::wstring& operation)
	{
		if (!running)
			return S_OK;
		const HRESULT hr = client->Stop();
		if (FAILED(hr))
		{
			operation = L"Stop(burst restart)";
			return hr;
		}
		running = false;
		return S_OK;
	}

	void close()
	{
		render.reset();
		client.reset();
		mix.reset();
		renderEvent.reset();
		running = false;
	}

private:
	HRESULT submitExclusiveZeros(std::wstring& operation)
	{
		BYTE* data = nullptr;
		HRESULT hr = render->GetBuffer(bufferFrames, &data);
		if (FAILED(hr))
		{
			operation = L"GetBuffer(exclusive burst zeros)";
			return hr;
		}
		std::memset(data, 0, static_cast<size_t>(bufferFrames) * exclusiveFormat.get()->nBlockAlign);
		hr = render->ReleaseBuffer(bufferFrames, 0);
		if (FAILED(hr))
		{
			operation = L"ReleaseBuffer(exclusive burst zeros)";
			return hr;
		}
		return S_OK;
	}

	HRESULT submitExclusiveTimeline(std::wstring& operation)
	{
		if (submittedFrames >= timelineFrames)
			return S_OK;
		BYTE* data = nullptr;
		HRESULT hr = render->GetBuffer(bufferFrames, &data);
		if (FAILED(hr))
		{
			operation = L"GetBuffer(exclusive burst)";
			return hr;
		}
		const unsigned sampleBytes = exclusiveFormat.bytesPerSample();
		constexpr double pi = 3.1415926535897932384626433832795;
		for (UINT32 frame = 0; frame < bufferFrames; frame++)
		{
			const uint64_t timelineFrame = submittedFrames + frame;
			for (unsigned channel = 0; channel < channels; channel++)
			{
				float value = 0.0f;
				if (!rawSamples.empty() && timelineFrame >= leadFrames && timelineFrame < leadFrames + burstFrames)
				{
					const size_t sample = static_cast<size_t>(timelineFrame - leadFrames) * channels + channel;
					value = rawSamples[sample];
				}
				else if (rawSamples.empty() && timelineFrame >= leadFrames && timelineFrame < leadFrames + burstFrames)
				{
					const uint64_t burstFrame = timelineFrame - leadFrames;
					double envelope = 1.0;
					if (fadeFrames > 1 && burstFrame < fadeFrames)
						envelope *= 0.5 - 0.5 * std::cos(pi * burstFrame / (fadeFrames - 1));
					const uint64_t framesAfter = burstFrames - 1 - burstFrame;
					if (fadeFrames > 1 && framesAfter < fadeFrames)
						envelope *= 0.5 - 0.5 * std::cos(pi * framesAfter / (fadeFrames - 1));
					value = static_cast<float>(amplitude * envelope
						* std::sin(2.0 * pi * tone * burstFrame / rate));
				}
				const size_t sample = (static_cast<size_t>(frame) * channels + channel) * sampleBytes;
				writePcmSample(data + sample, exclusiveFormat, value);
			}
		}
		hr = render->ReleaseBuffer(bufferFrames, 0);
		if (FAILED(hr))
		{
			operation = L"ReleaseBuffer(exclusive burst)";
			return hr;
		}
		submittedFrames += bufferFrames;
		return S_OK;
	}

	HRESULT submitTimeline(std::wstring& operation)
	{
		if (exclusive)
			return submitExclusiveTimeline(operation);
		UINT32 padding = 0;
		HRESULT hr = client->GetCurrentPadding(&padding);
		if (FAILED(hr))
		{
			operation = L"GetCurrentPadding(burst)";
			return hr;
		}
		if (padding >= bufferFrames || submittedFrames >= timelineFrames)
			return S_OK;
		const uint64_t available = bufferFrames - padding;
		const UINT32 frames = static_cast<UINT32>((std::min)(available, timelineFrames - submittedFrames));
		BYTE* data = nullptr;
		hr = render->GetBuffer(frames, &data);
		if (FAILED(hr))
		{
			operation = L"GetBuffer(burst)";
			return hr;
		}
		float* output = reinterpret_cast<float*>(data);
		constexpr double pi = 3.1415926535897932384626433832795;
		for (UINT32 frame = 0; frame < frames; frame++)
		{
			const uint64_t timelineFrame = submittedFrames + frame;
			const size_t offset = static_cast<size_t>(frame) * channels;
			if (!rawSamples.empty() && timelineFrame >= leadFrames && timelineFrame < leadFrames + burstFrames)
			{
				const size_t first = static_cast<size_t>(timelineFrame - leadFrames) * channels;
				std::copy_n(rawSamples.begin() + static_cast<std::ptrdiff_t>(first), channels, &output[offset]);
				continue;
			}
			float value = 0.0f;
			if (timelineFrame >= leadFrames && timelineFrame < leadFrames + burstFrames)
			{
				const uint64_t burstFrame = timelineFrame - leadFrames;
				double envelope = 1.0;
				if (fadeFrames > 1 && burstFrame < fadeFrames)
					envelope *= 0.5 - 0.5 * std::cos(pi * burstFrame / (fadeFrames - 1));
				const uint64_t framesAfter = burstFrames - 1 - burstFrame;
				if (fadeFrames > 1 && framesAfter < fadeFrames)
					envelope *= 0.5 - 0.5 * std::cos(pi * framesAfter / (fadeFrames - 1));
				value = static_cast<float>(amplitude * envelope
					* std::sin(2.0 * pi * tone * burstFrame / rate));
			}
			for (unsigned channel = 0; channel < channels; channel++)
				output[offset + channel] = value;
		}
		hr = render->ReleaseBuffer(frames, 0);
		if (FAILED(hr))
		{
			operation = L"ReleaseBuffer(burst)";
			return hr;
		}
		submittedFrames += frames;
		return S_OK;
	}

	ComPtr<IAudioClient> client;
	ComPtr<IAudioRenderClient> render;
	winutil::CoTaskMem<WAVEFORMATEX> mix;
	ExclusivePcmFormat exclusiveFormat;
	std::wstring formatDescription;
	OwnedHandle renderEvent;
	UINT32 bufferFrames = 0;
	unsigned rate = 0;
	unsigned channels = 0;
	double tone = 0.0;
	double amplitude = 0.0;
	uint64_t leadFrames = 0;
	uint64_t burstFrames = 0;
	std::vector<float> rawSamples;
	uint64_t fadeFrames = 0;
	uint64_t timelineFrames = 0;
	uint64_t submittedFrames = 0;
	bool exclusive = false;
	bool exclusiveRestartReady = false;
	bool running = false;
};

HRESULT writeAll(HANDLE file, const void* data, size_t bytes)
{
	const auto* source = static_cast<const unsigned char*>(data);
	size_t offset = 0;
	while (offset < bytes)
	{
		const DWORD chunk = static_cast<DWORD>((std::min)(bytes - offset,
			static_cast<size_t>((std::numeric_limits<DWORD>::max)())));
		DWORD written = 0;
		if (!WriteFile(file, &source[offset], chunk, &written, nullptr))
			return HRESULT_FROM_WIN32(GetLastError());
		if (written == 0)
			return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
		offset += written;
	}
	return S_OK;
}

void putLe16(unsigned char* output, uint16_t value)
{
	output[0] = static_cast<unsigned char>(value);
	output[1] = static_cast<unsigned char>(value >> 8);
}

void putLe32(unsigned char* output, uint32_t value)
{
	output[0] = static_cast<unsigned char>(value);
	output[1] = static_cast<unsigned char>(value >> 8);
	output[2] = static_cast<unsigned char>(value >> 16);
	output[3] = static_cast<unsigned char>(value >> 24);
}

HRESULT writeFloatWav(const std::wstring& path, unsigned rate, unsigned channels,
	const std::vector<float>& samples, std::wstring& operation)
{
	if (channels == 0 || channels > (std::numeric_limits<uint16_t>::max)() / sizeof(float)
		|| samples.size() % channels != 0
		|| samples.size() > ((std::numeric_limits<uint32_t>::max)() - 36u) / sizeof(float)
		|| static_cast<uint64_t>(rate) * channels * sizeof(float) > (std::numeric_limits<uint32_t>::max)())
	{
		operation = L"prepare WAV header";
		return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
	}
	const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(float));
	unsigned char header[44] = {};
	std::memcpy(header, "RIFF", 4);
	putLe32(header + 4, 36u + dataBytes);
	std::memcpy(header + 8, "WAVEfmt ", 8);
	putLe32(header + 16, 16);
	putLe16(header + 20, WAVE_FORMAT_IEEE_FLOAT);
	putLe16(header + 22, static_cast<uint16_t>(channels));
	putLe32(header + 24, rate);
	putLe32(header + 28, rate * static_cast<uint32_t>(channels) * sizeof(float));
	putLe16(header + 32, static_cast<uint16_t>(channels * sizeof(float)));
	putLe16(header + 34, 32);
	std::memcpy(header + 36, "data", 4);
	putLe32(header + 40, dataBytes);

	HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		operation = L"CreateFile(wav)";
		return HRESULT_FROM_WIN32(GetLastError());
	}
	HRESULT hr = writeAll(file, header, sizeof(header));
	if (FAILED(hr))
		operation = L"WriteFile(wav header)";
	if (SUCCEEDED(hr) && !samples.empty())
	{
		hr = writeAll(file, samples.data(), samples.size() * sizeof(float));
		if (FAILED(hr))
			operation = L"WriteFile(wav samples)";
	}
	if (!CloseHandle(file) && SUCCEEDED(hr))
	{
		hr = HRESULT_FROM_WIN32(GetLastError());
		operation = L"CloseHandle(wav)";
	}
	return hr;
}

long long mapQpcToCaptureFrame(long long eventQpc, const std::vector<CapturePacketStamp>& packets,
	unsigned rate, unsigned long long captureFrames)
{
	if (packets.empty())
		return -1;
	auto project = [rate](const CapturePacketStamp& packet, long long qpc) {
		return static_cast<long double>(packet.frame)
			+ static_cast<long double>(qpc - static_cast<long long>(packet.qpc100ns)) * rate / 10000000.0L;
	};
	long double frame = 0.0;
	if (eventQpc <= static_cast<long long>(packets.front().qpc100ns))
	{
		frame = project(packets.front(), eventQpc);
	}
	else
	{
		bool interpolated = false;
		for (size_t i = 1; i < packets.size(); i++)
		{
			const CapturePacketStamp& before = packets[i - 1];
			const CapturePacketStamp& after = packets[i];
			if (after.qpc100ns > before.qpc100ns
				&& eventQpc <= static_cast<long long>(after.qpc100ns))
			{
				const long double fraction = static_cast<long double>(eventQpc
					- static_cast<long long>(before.qpc100ns))
					/ static_cast<long double>(after.qpc100ns - before.qpc100ns);
				frame = before.frame + fraction * static_cast<long double>(after.frame - before.frame);
				interpolated = true;
				break;
			}
		}
		if (!interpolated)
			frame = project(packets.back(), eventQpc);
	}
	frame = (std::max)(0.0L, (std::min)(frame, static_cast<long double>(captureFrames)));
	return static_cast<long long>(std::llround(frame));
}

struct TailEnvelope
{
	long long startFrame = 0;
	std::vector<double> db;
};

TailEnvelope measureTailEnvelope(const std::vector<float>& samples, unsigned rate, unsigned channels,
	long long burstFrame)
{
	TailEnvelope envelope;
	const unsigned long long captureFrames = static_cast<unsigned long long>(samples.size() / channels);
	const long long preBurstFrames = static_cast<long long>(std::llround(rate * 0.5));
	envelope.startFrame = (std::max)(0LL, burstFrame - preBurstFrames);
	const unsigned long long windowFrames = (std::max)(UINT64_C(1),
		static_cast<uint64_t>(std::llround(rate * 0.05)));
	for (unsigned long long first = static_cast<unsigned long long>(envelope.startFrame);
		first < captureFrames; first += windowFrames)
	{
		const unsigned long long last = (std::min)(captureFrames, first + windowFrames);
		long double squareSum = 0.0;
		for (unsigned long long frame = first; frame < last; frame++)
		{
			for (unsigned channel = 0; channel < channels; channel++)
			{
				const long double sample = samples[static_cast<size_t>(frame) * channels + channel];
				squareSum += sample * sample;
			}
		}
		const long double sampleCount = static_cast<long double>(last - first) * channels;
		const double rms = std::sqrt(static_cast<double>(squareSum / sampleCount));
		double db = rms > 0.0 ? 20.0 * std::log10(rms) : -200.0;
		if (!std::isfinite(db) || db < -200.0)
			db = -200.0;
		envelope.db.push_back(std::round(db * 10.0) / 10.0);
	}
	return envelope;
}

bool tailJobsHealthy(const TailCaptureJob& capture, const TailHolderJob* holder,
	std::wstring& operation, HRESULT& hr)
{
	if (capture.failure.failed.load(std::memory_order_acquire))
	{
		operation = capture.failure.operation;
		hr = capture.failure.hr;
		return false;
	}
	if (holder != nullptr && holder->failure.failed.load(std::memory_order_acquire))
	{
		operation = holder->failure.operation;
		hr = holder->failure.hr;
		return false;
	}
	return true;
}

bool waitUntilQpc(long long deadline, const TailCaptureJob& capture, const TailHolderJob* holder,
	std::wstring& operation, HRESULT& hr)
{
	while (true)
	{
		if (!tailJobsHealthy(capture, holder, operation, hr))
			return false;
		const long long remaining = deadline - queryQpc100ns();
		if (remaining <= 0)
			return true;
		const DWORD sleepMs = static_cast<DWORD>((std::max)(1LL, (std::min)(20LL, remaining / 10000)));
		Sleep(sleepMs);
	}
}

void printTailFailure(const std::wstring& operation, HRESULT hr)
{
	fwprintf(stderr, L"%s failed: 0x%08X\n", operation.c_str(), static_cast<unsigned>(hr));
}

int runTailTimeline(IMMDevice* renderDevice, IMMDevice* captureDevice, const Options& options)
{
	TailCaptureJob capture;
	capture.device = captureDevice;
	capture.exclusive = options.captureExclusive;
	TailHolderJob holder;
	const TailHolderJob* holderJob = nullptr;
	TailBurstStream burst;
	std::thread captureThread;
	std::thread holderThread;
	std::wstring failureOperation;
	HRESULT failureHr = S_OK;
	long long burstQpc = 0;
	long long stopQpc = 0;
	long long restartQpc = 0;
	bool measured = false;

	HRESULT hr = capture.prepare(failureOperation);
	if (FAILED(hr))
	{
		printTailFailure(failureOperation, hr);
		return 1;
	}
	captureThread = std::thread(&TailCaptureJob::run, &capture);
	DWORD wait = WaitForSingleObject(capture.readyEvent.get(), INFINITE);
	if (wait == WAIT_FAILED)
	{
		failureOperation = L"WaitForSingleObject(capture ready)";
		failureHr = HRESULT_FROM_WIN32(GetLastError());
	}
	else if (!capture.started.load(std::memory_order_acquire))
	{
		failureOperation = capture.failure.operation;
		failureHr = capture.failure.hr;
	}

	if (SUCCEEDED(failureHr) && (options.tailScenario == TailScenario::HoldZeros
		|| options.tailScenario == TailScenario::HoldSilent || options.tailScenario == TailScenario::HoldDither))
	{
		holder.device = renderDevice;
		holder.scenario = options.tailScenario;
		holderJob = &holder;
		hr = holder.prepare(failureOperation);
		if (FAILED(hr))
		{
			failureHr = hr;
		}
		else
		{
			holderThread = std::thread(&TailHolderJob::run, &holder);
			wait = WaitForSingleObject(holder.readyEvent.get(), INFINITE);
			if (wait == WAIT_FAILED)
			{
				failureOperation = L"WaitForSingleObject(holder ready)";
				failureHr = HRESULT_FROM_WIN32(GetLastError());
			}
			else if (!holder.started.load(std::memory_order_acquire))
			{
				failureOperation = holder.failure.operation;
				failureHr = holder.failure.hr;
			}
		}
	}

	if (SUCCEEDED(failureHr))
	{
		const long long settleDeadline = queryQpc100ns() + 10000000LL;
		if (!waitUntilQpc(settleDeadline, capture, holderJob, failureOperation, failureHr))
			failureHr = FAILED(failureHr) ? failureHr : E_FAIL;
	}
	if (SUCCEEDED(failureHr))
	{
		hr = burst.open(renderDevice, options, failureOperation);
		if (FAILED(hr))
			failureHr = hr;
	}
	if (SUCCEEDED(failureHr))
	{
		hr = burst.start(burstQpc, failureOperation);
		if (FAILED(hr))
			failureHr = hr;
	}
	if (SUCCEEDED(failureHr))
	{
		hr = burst.submitRemainder(failureOperation);
		if (FAILED(hr))
			failureHr = hr;
	}
	if (SUCCEEDED(failureHr))
	{
		hr = burst.drainAndStop(stopQpc, failureOperation);
		if (FAILED(hr))
			failureHr = hr;
	}

	if (SUCCEEDED(failureHr))
	{
		const long long tailTicks = static_cast<long long>(std::llround(options.tailSeconds * 10000000.0));
		long long captureDeadline = stopQpc + tailTicks;
		if (options.tailScenario == TailScenario::Restart)
		{
			const long long restartTicks = static_cast<long long>(std::llround(options.restartAfter * 10000000.0));
			const long long restartDeadline = stopQpc + restartTicks;
			captureDeadline += restartTicks;
			if (waitUntilQpc(restartDeadline, capture, holderJob, failureOperation, failureHr))
			{
				hr = burst.restart(restartQpc, failureOperation);
				if (FAILED(hr))
					failureHr = hr;
			}
			else
			{
				failureHr = FAILED(failureHr) ? failureHr : E_FAIL;
			}
			while (SUCCEEDED(failureHr) && queryQpc100ns() < captureDeadline)
			{
				if (!tailJobsHealthy(capture, holderJob, failureOperation, failureHr))
				{
					failureHr = FAILED(failureHr) ? failureHr : E_FAIL;
					break;
				}
				hr = burst.topUpZeros(failureOperation);
				if (FAILED(hr))
				{
					failureHr = hr;
					break;
				}
				hr = burst.waitForBuffer(20, failureOperation);
				if (FAILED(hr))
				{
					failureHr = hr;
					break;
				}
			}
		}
		else if (!waitUntilQpc(captureDeadline, capture, holderJob, failureOperation, failureHr))
		{
			failureHr = FAILED(failureHr) ? failureHr : E_FAIL;
		}
		measured = SUCCEEDED(failureHr);
	}

	if (holderThread.joinable())
	{
		holder.requestStop();
		holderThread.join();
	}
	std::wstring cleanupOperation;
	hr = burst.stopAtEnd(cleanupOperation);
	if (FAILED(hr) && SUCCEEDED(failureHr))
	{
		failureOperation = cleanupOperation;
		failureHr = hr;
	}
	burst.close();
	capture.requestStop();
	if (captureThread.joinable())
		captureThread.join();
	if (holderJob != nullptr && holder.failure.failed.load(std::memory_order_acquire) && SUCCEEDED(failureHr))
	{
		failureOperation = holder.failure.operation;
		failureHr = holder.failure.hr;
	}
	if (capture.failure.failed.load(std::memory_order_acquire) && SUCCEEDED(failureHr))
	{
		failureOperation = capture.failure.operation;
		failureHr = capture.failure.hr;
	}
	if (!measured || FAILED(failureHr))
	{
		printTailFailure(failureOperation.empty() ? L"tail-timeline" : failureOperation,
			FAILED(failureHr) ? failureHr : E_FAIL);
		return 1;
	}
	if (capture.packets.empty() || capture.channels == 0 || capture.samples.empty())
	{
		printTailFailure(L"capture packet collection", E_FAIL);
		return 1;
	}

	hr = writeFloatWav(options.wavPath, capture.rate, capture.channels, capture.samples, failureOperation);
	if (FAILED(hr))
	{
		printTailFailure(failureOperation, hr);
		return 1;
	}
	const unsigned long long captureFrames = static_cast<unsigned long long>(capture.samples.size() / capture.channels);
	const long long burstFrame = mapQpcToCaptureFrame(burstQpc, capture.packets, capture.rate, captureFrames);
	const long long stopFrame = mapQpcToCaptureFrame(stopQpc, capture.packets, capture.rate, captureFrames);
	const long long restartFrame = options.tailScenario == TailScenario::Restart
		? mapQpcToCaptureFrame(restartQpc, capture.packets, capture.rate, captureFrames) : -1;
	const TailEnvelope envelope = measureTailEnvelope(capture.samples, capture.rate, capture.channels, burstFrame);

	if (options.json)
	{
		probesupport::JsonLine line;
		line.append("{\"mode\":\"tail-timeline\",\"scenario\":\"%s\",\"leadMs\":%d,\"rate\":%u,\"channels\":%u,"
			"\"renderShare\":\"%s\",\"captureShare\":\"%s\",",
			probesupport::jsonEscape(options.tailScenarioName).c_str(), options.leadMs, capture.rate, capture.channels,
			options.renderExclusive ? "exclusive" : "shared", options.captureExclusive ? "exclusive" : "shared");
		if (options.renderExclusive)
			line.append("\"renderFormat\":\"%s\",",
				probesupport::jsonEscape(burst.exclusiveFormatDescription()).c_str());
		if (options.captureExclusive)
			line.append("\"captureFormat\":\"%s\",", probesupport::jsonEscape(capture.formatDescription).c_str());
		line.append("\"captureFrames\":%llu,\"discontinuities\":%llu,\"burstFrame\":%lld,\"stopFrame\":%lld,"
			"\"restartFrame\":%lld,\"envelopeStartFrame\":%lld,\"envelopeDb\":[",
			captureFrames, capture.discontinuities, burstFrame, stopFrame, restartFrame, envelope.startFrame);
		for (size_t i = 0; i < envelope.db.size(); i++)
			line.append("%s%.1f", i == 0 ? "" : ",", envelope.db[i]);
		line.append("],\"wav\":\"%s\"}", probesupport::jsonEscape(options.wavPath).c_str());
		line.write();
	}
	else
	{
		printf("mode tail-timeline, scenario %ls, lead %d ms, %u Hz, %u channels\n",
			options.tailScenarioName.c_str(), options.leadMs, capture.rate, capture.channels);
		printf("captureFrames %llu, discontinuities %llu\n", captureFrames, capture.discontinuities);
		printf("burstFrame %lld, stopFrame %lld, restartFrame %lld\n", burstFrame, stopFrame, restartFrame);
		printf("envelopeStartFrame %lld, envelopeDb:", envelope.startFrame);
		for (double db : envelope.db)
			printf(" %.1f", db);
		printf("\nwav %ls\n", options.wavPath.c_str());
	}
	return 0;
}

}

int wmain(int argc, wchar_t** argv)
{
	Options o;
	if (!parse(argc, argv, o))
	{
		usage();
		return 1;
	}

	const ComApartment apartment(COINIT_MULTITHREADED);
	HRESULT hr = apartment.status();
	if (FAILED(hr))
	{
		fwprintf(stderr, L"CoInitializeEx failed: 0x%08X\n", hr);
		return 1;
	}

	int result = 1;
	{
		ComPtr<IMMDeviceEnumerator> enumerator;
		hr = probesupport::wasapi::createEnumerator(enumerator, CLSCTX_ALL);
		if (FAILED(hr))
		{
			fwprintf(stderr, L"MMDeviceEnumerator failed: 0x%08X\n", hr);
			return 1;
		}
		if (o.list)
		{
			listEndpoints(enumerator.get());
			return 0;
		}
		if (o.watchRenderOpensSet)
		{
			ComPtr<IMMDevice> watchedRender = probesupport::wasapi::findEndpoint(
				enumerator.get(), eRender, o.renderName, o.renderId);
			if (!watchedRender)
			{
				fwprintf(stderr, L"no active render endpoint matches\n");
			}
			else
			{
				result = watchRenderOpens(watchedRender.get(), probesupport::wasapi::friendlyName(watchedRender.get()),
					o.watchRenderOpens, o.stopFile);
			}
			return result;
		}

		if (o.tailScenario != TailScenario::None)
		{
			ComPtr<IMMDevice> tailCapture = probesupport::wasapi::findEndpoint(
				enumerator.get(), eCapture, o.captureName, o.captureId);
			if (!tailCapture)
			{
				fwprintf(stderr, L"no active capture endpoint matches\n");
				return 1;
			}
			ComPtr<IMMDevice> tailRender = probesupport::wasapi::findEndpoint(
				enumerator.get(), eRender, o.renderName, o.renderId);
			if (!tailRender)
			{
				fwprintf(stderr, L"no active render endpoint matches\n");
				return 1;
			}
			return runTailTimeline(tailRender.get(), tailCapture.get(), o);
		}

		ComPtr<IMMDevice> capture = probesupport::wasapi::findEndpoint(
			enumerator.get(), eCapture, o.captureName, o.captureId);
		if (!capture)
		{
			fwprintf(stderr, L"no active capture endpoint matches\n");
			return 1;
		}
		ComPtr<IMMDevice> render;
		if (!o.noRender)
		{
			render = probesupport::wasapi::findEndpoint(enumerator.get(), eRender, o.renderName, o.renderId);
			if (!render)
			{
				fwprintf(stderr, L"no active render endpoint matches\n");
				return 1;
			}
		}
		const std::wstring captureLabel = probesupport::wasapi::friendlyName(capture.get());
		const std::wstring renderLabel = render ? probesupport::wasapi::friendlyName(render.get()) : L"(none)";
		fwprintf(stderr, L"capture: %s\nrender:  %s\n", captureLabel.c_str(), renderLabel.c_str());

		// The capture stream first, so the APO chain is in place before the
		// tone starts; the settling time absorbs both start-ups.
		const long long openStartUnixMs = unixMs();
		LARGE_INTEGER callStart, callEnd;
		ComPtr<IAudioClient> client;
		QueryPerformanceCounter(&callStart);
		hr = probesupport::wasapi::activateAudioClient(capture.get(), client, CLSCTX_ALL);
		QueryPerformanceCounter(&callEnd);
		const double activateMs = elapsedMs(callStart, callEnd);
		if (FAILED(hr))
		{
			fwprintf(stderr, L"Activate(capture) failed: 0x%08X\n", hr);
			return 1;
		}
		if (o.category >= 0 || o.raw)
		{
			ComPtr<IAudioClient2> client2;
			if (FAILED(client->QueryInterface(__uuidof(IAudioClient2), reinterpret_cast<void**>(client2.put()))))
			{
				fwprintf(stderr, L"IAudioClient2 is not available; cannot set the stream category\n");
				return 1;
			}
			AudioClientProperties props = {};
			props.cbSize = sizeof(props);
			props.bIsOffload = FALSE;
			props.eCategory = o.category >= 0 ? (AUDIO_STREAM_CATEGORY)o.category : AudioCategory_Other;
			props.Options = o.raw ? AUDCLNT_STREAMOPTIONS_RAW : AUDCLNT_STREAMOPTIONS_NONE;
			hr = client2->SetClientProperties(&props);
			if (FAILED(hr))
			{
				// AUDCLNT_E_RAW_MODE_UNSUPPORTED: the driver declares no raw mode
				// (legacy drivers declare no modes at all), which is a fact about
				// the endpoint, not a failure of the probe.
				if (hr == AUDCLNT_E_RAW_MODE_UNSUPPORTED)
					fwprintf(stderr, L"the endpoint's driver supports no raw mode (AUDCLNT_E_RAW_MODE_UNSUPPORTED)\n");
				else
					fwprintf(stderr, L"SetClientProperties failed: 0x%08X\n", hr);
				return 1;
			}
		}
		WAVEFORMATEX* mix = nullptr;
		hr = client->GetMixFormat(&mix);
		if (FAILED(hr))
		{
			fwprintf(stderr, L"GetMixFormat(capture) failed: 0x%08X\n", hr);
			return 1;
		}
		WAVEFORMATEXTENSIBLE fmt = floatFormatLike(mix);
		CoTaskMemFree(mix);
		const unsigned rate = fmt.Format.nSamplesPerSec;
		const unsigned channels = fmt.Format.nChannels;
		QueryPerformanceCounter(&callStart);
		hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
			AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
			2000000, 0, &fmt.Format, nullptr);
		QueryPerformanceCounter(&callEnd);
		const double initializeMs = elapsedMs(callStart, callEnd);
		if (FAILED(hr))
		{
			fwprintf(stderr, L"Initialize(capture) failed: 0x%08X\n", hr);
			return 1;
		}
		ComPtr<IAudioCaptureClient> captureClient;
		hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(captureClient.put()));
		if (FAILED(hr))
		{
			fwprintf(stderr, L"GetService(IAudioCaptureClient) failed: 0x%08X\n", hr);
			return 1;
		}
		QueryPerformanceCounter(&callStart);
		hr = client->Start();
		QueryPerformanceCounter(&callEnd);
		const double startMs = elapsedMs(callStart, callEnd);
		const LARGE_INTEGER firstPacketStart = callEnd;
		if (FAILED(hr))
		{
			fwprintf(stderr, L"Start(capture) failed: 0x%08X\n", hr);
			return 1;
		}

		RenderJob job;
		std::thread renderer;
		if (render)
		{
			job.device = render.get();
			job.tone = o.tone;
			job.amplitude = o.amplitude;
			job.periodRequest = o.period;
			job.holdDefault = o.holdDefault;
			renderer = std::thread(renderThread, &job);
			while (!job.started)
				Sleep(5);
			if (FAILED(job.hr))
			{
				fwprintf(stderr, L"%s failed: 0x%08X\n", job.failure.c_str(), job.hr);
				job.stop = true;
				renderer.join();
				client->Stop();
				return 1;
			}
		}

		// Measure: per-channel RMS over the window, and a Goertzel bin at
		// the tone on channel 0 so a level reading cannot be faked by noise.
		const unsigned long long settleFrames = (unsigned long long)(o.settle * rate);
		const unsigned long long measureFrames = (unsigned long long)(o.seconds * rate);
		probesupport::ToneLevelMeter meter(channels, rate, o.tone);
		unsigned long long seen = 0, counted = 0, silentPackets = 0;
		double firstPacketMs = -1.0;
		const DWORD deadline = GetTickCount() + (DWORD)((o.settle + o.seconds) * 1000.0) + 3000;
		HRESULT captureError = S_OK;
		// A window the deadline cut short fails the run (exit 3) after the
		// reading is printed: a gain measured over less than the requested
		// window is not the measurement that was asked for (audit #348 TD-73;
		// it used to pass).
		bool cutShort = false;
		while (counted < measureFrames)
		{
			if (GetTickCount() > deadline)
			{
				fwprintf(stderr, L"capture delivered %llu of %llu frames before the deadline\n", counted, measureFrames);
				cutShort = true;
				break;
			}
			UINT32 packet = 0;
			hr = captureClient->GetNextPacketSize(&packet);
			if (FAILED(hr))
			{
				captureError = hr;
				break;
			}
			if (packet > 0 && firstPacketMs < 0.0)
			{
				LARGE_INTEGER firstPacketEnd;
				QueryPerformanceCounter(&firstPacketEnd);
				firstPacketMs = elapsedMs(firstPacketStart, firstPacketEnd);
			}
			while (packet > 0 && counted < measureFrames)
			{
				BYTE* data = nullptr;
				UINT32 frames = 0;
				DWORD flags = 0;
				hr = captureClient->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
				if (FAILED(hr))
				{
					captureError = hr;
					break;
				}
				const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
				const float* samples = reinterpret_cast<const float*>(data);
				for (UINT32 f = 0; f < frames; f++, seen++)
				{
					if (seen < settleFrames || counted >= measureFrames)
						continue;
					meter.addFrame(samples + static_cast<size_t>(f) * channels, silent);
					counted++;
				}
				if (silent && seen > settleFrames)
					silentPackets++;
				captureClient->ReleaseBuffer(frames);
				hr = captureClient->GetNextPacketSize(&packet);
				if (FAILED(hr))
				{
					captureError = hr;
					break;
				}
				if (packet > 0 && firstPacketMs < 0.0)
				{
					LARGE_INTEGER firstPacketEnd;
					QueryPerformanceCounter(&firstPacketEnd);
					firstPacketMs = elapsedMs(firstPacketStart, firstPacketEnd);
				}
			}
			if (FAILED(captureError))
				break;
			Sleep(5);
		}

		client->Stop();
		if (renderer.joinable())
		{
			job.stop = true;
			renderer.join();
		}

		if (FAILED(captureError))
		{
			fwprintf(stderr, L"capture failed: 0x%08X\n", captureError);
		}
		else if (counted == 0)
		{
			fwprintf(stderr, L"nothing captured\n");
		}
		else
		{
			const double toneDb = probesupport::amplitudeToDb(meter.toneAmplitude() / std::sqrt(2.0));
			const double expectedToneDb = probesupport::amplitudeToDb(o.amplitude / std::sqrt(2.0));
			const double gainDb = toneDb - expectedToneDb;
			const std::vector<double> rmsDb = meter.rmsDb();

			if (o.json)
			{
				probesupport::JsonLine line;
				line.append("{\"capture\":\"%ls\",\"render\":\"%ls\",\"category\":\"%ls\",\"raw\":%s,\"rate\":%u,\"channels\":%u,"
					"\"frames\":%llu,\"requestedFrames\":%llu,\"silentPackets\":%llu,"
					"\"renderRate\":%u,\"renderPeriodFrames\":%u,\"engineDefaultPeriodFrames\":%u,\"engineMinPeriodFrames\":%u,"
					"\"enginePeriodFrames\":%u,\"holdEnginePeriodFrames\":%u,"
					"\"activateMs\":%.1f,\"initializeMs\":%.1f,\"startMs\":%.1f,\"firstPacketMs\":%.1f,\"openStartUnixMs\":%lld,\"rmsDb\":[",
					captureLabel.c_str(), renderLabel.c_str(), o.categoryName.c_str(), o.raw ? "true" : "false",
					rate, channels, counted, measureFrames, silentPackets,
					job.rate, job.requestedPeriod, job.defaultPeriod, job.minPeriod, job.enginePeriod, job.holdEnginePeriod,
					activateMs, initializeMs, startMs, firstPacketMs, openStartUnixMs);
				for (unsigned c = 0; c < channels; c++)
					line.append("%s%.2f", c ? "," : "", rmsDb[c]);
				line.append("],\"toneDb\":%.2f,\"expectedToneDb\":%.2f,\"gainDb\":%.2f}", toneDb, expectedToneDb, gainDb);
				line.write();
			}
			else
			{
				printf("capture %ls <- render %ls (%ls%s) %u Hz %u ch, %llu frames, %llu silent packets\n",
					captureLabel.c_str(), renderLabel.c_str(), o.categoryName.c_str(), o.raw ? ", raw" : "", rate, channels, counted, silentPackets);
				printf("open: activate %.1f ms, initialize %.1f ms, start %.1f ms, first packet %.1f ms\n",
					activateMs, initializeMs, startMs, firstPacketMs);
				printf("rms dBFS:");
				for (unsigned c = 0; c < channels; c++)
					printf(" %.2f", rmsDb[c]);
				printf("\ntone %.0f Hz: %.2f dBFS, played at %.2f dBFS -> gain %.2f dB\n", o.tone, toneDb, expectedToneDb, gainDb);
				if (job.requestedPeriod != 0)
					printf("playback period %u frames at %u Hz (engine default %u, min %u); the engine ran at %u%s\n",
						job.requestedPeriod, job.rate, job.defaultPeriod, job.minPeriod, job.enginePeriod,
						job.holdDefault ? " after a held default-period stream" : "");
			}
			result = 0;
			if (cutShort)
			{
				fprintf(stderr, "only %llu of the %llu requested frames were measured; the reading is not valid\n",
					counted, measureFrames);
				result = 3;
			}
			else if (o.haveExpectation && std::fabs(gainDb - o.expectGainDb) > o.toleranceDb)
			{
				fprintf(stderr, "gain %.2f dB is outside %.2f +- %.2f dB\n", gainDb, o.expectGainDb, o.toleranceDb);
				result = 2;
			}
		}
	}
	return result;
}
