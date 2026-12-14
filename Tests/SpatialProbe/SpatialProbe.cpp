/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "platform/windows/ComPtr.h"
#include "platform/windows/Win32Resource.h"
#include "runtime/lifetime/ScopeExit.h"
#include "Tests/ProbeSupport/CommandLine.h"
#include "Tests/ProbeSupport/JsonLine.h"

#include <mmdeviceapi.h>
#include <audioclient.h>
#include <SpatialAudioClient.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <thread>
#include <vector>

using winutil::ComPtr;

namespace
{
	constexpr UINT32 rate = 48000;
	constexpr double turn = 2 * std::numbers::pi;
	constexpr WAVEFORMATEX format = {WAVE_FORMAT_IEEE_FLOAT, 1, rate, rate * sizeof(float), sizeof(float), 32, 0};

	struct Options
	{
		int seconds = 10;
		int dynamic = 2;
		bool bed = false;
		bool list = false;
	};

	bool parse(int argc, wchar_t** argv, Options& options)
	{
		probesupport::CommandLine command;
		TCLAP::ValueArg<int> seconds("", "seconds", "Playback duration", false, options.seconds, "N", command.parser());
		TCLAP::ValueArg<int> dynamic("", "dynamic", "Moving objects", false, options.dynamic, "K", command.parser());
		TCLAP::SwitchArg bed("", "bed", "Add front left and right", command.parser());
		TCLAP::SwitchArg list("", "list", "Query the default output device only", command.parser());
		if (!command.parse(argc, argv))
			return false;
		options = {seconds.getValue(), dynamic.getValue(), bed.getValue(), list.getValue()};
		return options.seconds > 0 && options.dynamic >= 0 && (options.list || options.dynamic || options.bed);
	}

	int failure(const char* operation, HRESULT hr, bool unavailable = false)
	{
		std::fprintf(stderr, "%s: HRESULT 0x%08lX\n", operation, static_cast<unsigned long>(hr));
		if (unavailable)
			std::fprintf(stderr, "Spatial sound is not enabled on the default output device.\n");
		return unavailable ? 2 : 1;
	}

	HRESULT openStream(ISpatialAudioClient* client, HANDLE event, UINT32 count, bool bed,
		ComPtr<ISpatialAudioObjectRenderStream>& stream)
	{
		SpatialAudioObjectRenderStreamActivationParams params{};
		params.ObjectFormat = &format;
		params.StaticObjectTypeMask = bed ? AudioObjectType_FrontLeft | AudioObjectType_FrontRight : AudioObjectType_None;
		params.MaxDynamicObjectCount = count;
		params.Category = AudioCategory_GameEffects;
		params.EventHandle = event;

		PROPVARIANT activation;
		PropVariantInit(&activation);
		activation.vt = VT_BLOB;
		activation.blob.cbSize = sizeof(params);
		activation.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
		SCOPE_EXIT
		{
			// The blob borrows stack storage, not a CoTaskMem allocation.
			activation.blob = {};
			PropVariantClear(&activation);
		};
		return client->ActivateSpatialAudioStream(&activation, __uuidof(ISpatialAudioObjectRenderStream),
			reinterpret_cast<void**>(stream.put()));
	}

	HRESULT tone(ISpatialAudioObject* object, uint64_t start, UINT32 frames, double frequency, double amplitude)
	{
		BYTE* buffer = nullptr;
		UINT32 bytes = 0;
		HRESULT hr = object->GetBuffer(&buffer, &bytes);
		if (FAILED(hr))
			return hr;
		if (!buffer || bytes != frames * sizeof(float))
			return E_UNEXPECTED;
		auto* samples = reinterpret_cast<float*>(buffer);
		const double step = turn * frequency / rate;
		for (UINT32 i = 0; i < frames; ++i)
			samples[i] = static_cast<float>(amplitude * std::sin(step * (start + i)));
		return object->SetVolume(1.0f);
	}

	struct Objects
	{
		std::array<ComPtr<ISpatialAudioObject>, 2> bed;
		std::vector<ComPtr<ISpatialAudioObject>> moving;

		HRESULT activate(ISpatialAudioObjectRenderStream* stream, bool stereo)
		{
			if (stereo)
			{
				HRESULT hr = stream->ActivateSpatialAudioObject(AudioObjectType_FrontLeft, bed[0].put());
				if (FAILED(hr))
					return hr;
				hr = stream->ActivateSpatialAudioObject(AudioObjectType_FrontRight, bed[1].put());
				if (FAILED(hr))
					return hr;
			}
			for (size_t i = 0; i < moving.size(); ++i)
			{
				HRESULT hr = stream->ActivateSpatialAudioObject(AudioObjectType_Dynamic, moving[i].put());
				if (hr == SPTLAUDCLNT_E_NO_MORE_OBJECTS)
				{
					std::fprintf(stderr, "SPTLAUDCLNT_E_NO_MORE_OBJECTS: continuing with %zu dynamic objects.\n", i);
					moving.resize(i);
					break;
				}
				if (FAILED(hr))
					return hr;
			}
			return S_OK;
		}

		HRESULT write(uint64_t start, UINT32 frames) const
		{
			for (const auto& channel : bed)
			{
				if (!channel)
					continue;
				HRESULT hr = tone(channel.get(), start, frames, 220, 0.05);
				if (FAILED(hr))
					return hr;
			}
			for (size_t k = 0; k < moving.size(); ++k)
			{
				auto* object = moving[k].get();
				HRESULT hr = tone(object, start, frames, 330.0 * (k + 1), 0.1);
				if (FAILED(hr))
					return hr;
				const double angle = turn * (double(start) / (4 * rate) + double(k) / moving.size());
				hr = object->SetPosition(static_cast<float>(std::sin(angle)), 0, static_cast<float>(-std::cos(angle)));
				if (FAILED(hr))
					return hr;
			}
			return S_OK;
		}
	};

	int play(ISpatialAudioClient* client, const Options& options, UINT32 maximum)
	{
		winutil::UniqueHandle event(CreateEventW(nullptr, FALSE, FALSE, nullptr));
		if (!event)
			return failure("CreateEvent", HRESULT_FROM_WIN32(GetLastError()));
		const UINT32 count = (std::min)(maximum, static_cast<UINT32>(options.dynamic));
		ComPtr<ISpatialAudioObjectRenderStream> stream;
		HRESULT hr = openStream(client, event.get(), count, options.bed, stream);
		if (FAILED(hr))
			return failure("ActivateSpatialAudioStream", hr, true);

		Objects objects;
		objects.moving.resize(count);
		hr = stream->Start();
		if (FAILED(hr))
			return failure("Start", hr);
		SCOPE_EXIT { stream->Stop(); };

		uint64_t total = 0, periods = 0;
		UINT32 frames = 0;
		while (total < uint64_t(options.seconds) * rate)
		{
			const DWORD wait = WaitForSingleObject(event.get(), 2000);
			if (wait != WAIT_OBJECT_0)
				return failure("WaitForSingleObject", HRESULT_FROM_WIN32(wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError()));
			UINT32 available = 0;
			hr = stream->BeginUpdatingAudioObjects(&available, &frames);
			if (FAILED(hr))
				return failure("BeginUpdatingAudioObjects", hr);
			if (!periods)
				hr = objects.activate(stream.get(), options.bed);
			if (SUCCEEDED(hr))
				hr = frames ? objects.write(total, frames) : E_UNEXPECTED;
			const HRESULT end = stream->EndUpdatingAudioObjects();
			if (FAILED(hr))
				return failure("Update spatial objects", hr);
			if (FAILED(end))
				return failure("EndUpdatingAudioObjects", end);
			total += frames;
			++periods;
		}
		probesupport::JsonLine line;
		line.append("{\"seconds\":%d,\"periods\":%llu,\"dynamic\":%zu,\"bed\":%s,\"framesPerPeriod\":%u}",
			options.seconds, periods, objects.moving.size(), options.bed ? "true" : "false", frames);
		line.write();
		return 0;
	}

	int run(const Options& options)
	{
		winutil::ComApartment apartment(COINIT_MULTITHREADED);
		if (!apartment.isUsable())
			return failure("CoInitializeEx", apartment.status());
		ComPtr<IMMDeviceEnumerator> devices;
		HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
			__uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(devices.put()));
		if (FAILED(hr))
			return failure("CoCreateInstance", hr);
		ComPtr<IMMDevice> device;
		hr = devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put());
		if (FAILED(hr))
			return failure("GetDefaultAudioEndpoint", hr);
		ComPtr<ISpatialAudioClient> client;
		hr = device->Activate(__uuidof(ISpatialAudioClient), CLSCTX_INPROC_SERVER, nullptr,
			reinterpret_cast<void**>(client.put()));
		if (FAILED(hr))
			return failure("Activate(ISpatialAudioClient)", hr, true);

		UINT32 maximum = 0;
		AudioObjectType mask = AudioObjectType_None;
		const HRESULT dynamicResult = client->GetMaxDynamicObjectCount(&maximum);
		const HRESULT staticResult = client->GetNativeStaticObjectTypeMask(&mask);
		const HRESULT formatResult = client->IsAudioObjectFormatSupported(&format);
		if (options.list)
		{
			std::printf("GetMaxDynamicObjectCount: %u (HRESULT 0x%08lX)\n", maximum, static_cast<unsigned long>(dynamicResult));
			std::printf("GetNativeStaticObjectTypeMask: 0x%X (HRESULT 0x%08lX)\n",
				static_cast<unsigned>(mask), static_cast<unsigned long>(staticResult));
			std::printf("IsAudioObjectFormatSupported (48000 Hz mono float32): %s (HRESULT 0x%08lX)\n",
				formatResult == S_OK ? "yes" : "no", static_cast<unsigned long>(formatResult));
		}
		if (FAILED(dynamicResult) || !maximum)
			return failure("GetMaxDynamicObjectCount", dynamicResult, true);
		if (FAILED(staticResult))
			return failure("GetNativeStaticObjectTypeMask", staticResult, true);
		if (formatResult != S_OK)
			return failure("IsAudioObjectFormatSupported", formatResult);
		return options.list ? 0 : play(client.get(), options, maximum);
	}
}

int wmain(int argc, wchar_t** argv)
{
	Options options;
	if (!parse(argc, argv, options))
	{
		std::fprintf(stderr, "SpatialProbe.exe [--seconds N] [--dynamic K] [--bed] [--list]\n");
		return 1;
	}
	int result = 1;
	std::thread worker([&]
	{
		try
		{
			result = run(options);
		}
		catch (const std::exception& e)
		{
			std::fprintf(stderr, "SpatialProbe: %s\n", e.what());
		}
	});
	worker.join();
	return result;
}
