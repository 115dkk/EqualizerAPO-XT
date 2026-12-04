/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EqualizerAPOHost/Keepalive.h"
#include "EqualizerAPOHost/AppSessions.h"
#include "EqualizerAPOHost/KeepaliveFill.h"
#include "EqualizerAPOHost/TailKeepalivePolicy.h"

#include <algorithm>
#include <exception>
#include <map>
#include <memory>
#include <stop_token>
#include <string>
#include <utility>
#include <audioclient.h>
#include <mmdeviceapi.h>

#include "services/registry/DeviceAPOInfoKeys.h"
#include "devices/ReceiverEndpoints.h"
#include "platform/windows/ComPtr.h"
#include "platform/windows/EndpointId.h"
#include "platform/windows/Win32Resource.h"
#include "runtime/ipc/TailBeacon.h"
#include "services/logging/Logging.h"
#include "services/registry/WindowsRegistry.h"

namespace
{
	bool ditherWanted()
	{
		const IRegistry& registry = systemRegistry();
		try
		{
			return registry.keyExists(APP_REGPATH) && registry.valueExists(APP_REGPATH, L"SendKeepaliveFill")
				&& registry.readValue(APP_REGPATH, L"SendKeepaliveFill") == L"dither";
		}
		catch (const RegistryError& error)
		{
			LogFStatic(L"Send keepalive: cannot read fill setting, using zeros: %s", error.getMessage().c_str());
			return false;
		}
	}

	struct RenderStream
	{
		// The event outlives the client that holds it, and the render service
		// is released on this same thread before its parent client.
		winutil::UniqueHandle event;
		winutil::ComPtr<IMMDeviceEnumerator> enumerator;
		winutil::ComPtr<IMMDevice> device;
		winutil::ComPtr<IAudioClient> client;
		winutil::ComPtr<IAudioRenderClient> render;
		winutil::CoTaskMem<WAVEFORMATEX> format;
		UINT32 bufferFrames = 0;
		REFERENCE_TIME defaultPeriod = 0;
		bool started = false;
		bool dither = false;
		uint32_t rng = GetTickCount() ^ GetCurrentThreadId();

		~RenderStream()
		{
			if (started)
				client->Stop();
		}

		HRESULT fill(UINT32 frames)
		{
			if (frames == 0)
				return S_OK;
			BYTE* data = nullptr;
			HRESULT hr = render->GetBuffer(frames, &data);
			if (FAILED(hr))
				return hr;
			fillKeepalive(data, frames, *format.get(), dither, rng);
			// Never mark the packet silent: the receiving APO must be invoked.
			return render->ReleaseBuffer(frames, 0);
		}

		HRESULT open(const std::wstring& guid)
		{
			event.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
			if (!event)
				return HRESULT_FROM_WIN32(GetLastError());
			HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
				__uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(enumerator.put()));
			if (FAILED(hr))
				return hr;
			const std::wstring id = winutil::endpointId(false, guid);
			hr = enumerator->GetDevice(id.c_str(), device.put());
			if (FAILED(hr))
				return hr;
			hr = device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
				reinterpret_cast<void**>(client.put()));
			if (FAILED(hr))
				return hr;
			hr = client->GetMixFormat(format.put());
			if (FAILED(hr))
				return hr;
			if (!format || !keepaliveFormatSupported(*format.get()))
				return AUDCLNT_E_UNSUPPORTED_FORMAT;
			hr = client->GetDevicePeriod(&defaultPeriod, nullptr);
			if (FAILED(hr))
				return hr;
			// Whether all-zero, unflagged packets keep a post-mix APO running
			// every period has not been measured. SendKeepaliveFill="dither"
			// is the fallback without a patch; read it again on each reopen.
			dither = ditherWanted();
			hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
				0, 0, format.get(), nullptr);
			if (FAILED(hr))
				return hr;
			hr = client->SetEventHandle(event.get());
			if (FAILED(hr))
				return hr;
			hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(render.put()));
			if (FAILED(hr))
				return hr;
			hr = client->GetBufferSize(&bufferFrames);
			if (FAILED(hr))
				return hr;
			if (bufferFrames == 0)
				return E_UNEXPECTED;
			hr = fill(bufferFrames);
			if (FAILED(hr))
				return hr;
			hr = client->Start();
			if (SUCCEEDED(hr))
				started = true;
			return hr;
		}

		HRESULT pump()
		{
			UINT32 padding = 0;
			HRESULT hr = client->GetCurrentPadding(&padding);
			if (FAILED(hr))
				return hr;
			if (padding > bufferFrames)
				return E_UNEXPECTED;
			return fill(bufferFrames - padding);
		}

		HRESULT run(HANDLE stopEvent)
		{
			const HANDLE events[] = {stopEvent, event.get()};
			for (;;)
			{
				const DWORD waited = WaitForMultipleObjects(2, events, FALSE, 2000);
				if (waited == WAIT_OBJECT_0)
				{
					const HRESULT hr = client->Stop();
					started = false;
					return hr;
				}
				if (waited == WAIT_FAILED)
					return HRESULT_FROM_WIN32(GetLastError());
				if (waited == WAIT_TIMEOUT)
					return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
				if (waited != WAIT_OBJECT_0 + 1)
					return E_UNEXPECTED;
				const HRESULT hr = pump();
				if (FAILED(hr))
					return hr;
			}
		}
	};

	void receive(std::stop_token stop, const std::wstring& guid)
	{
		try
		{
			winutil::UniqueHandle stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
			if (!stopEvent)
			{
				LogFStatic(L"Send keepalive %s: gave up creating stop event (error %lu)", guid.c_str(), GetLastError());
				return;
			}
			std::stop_callback onStop(stop, [&] { SetEvent(stopEvent.get()); });
			HRESULT lastFailure = S_OK;
			bool lost = false;
			while (!stop.stop_requested())
			{
				HRESULT hr;
				{
					winutil::ComApartment apartment(COINIT_MULTITHREADED);
					hr = apartment.status();
					if (SUCCEEDED(hr))
					{
						RenderStream stream;
						hr = stream.open(guid);
						if (SUCCEEDED(hr))
						{
							lost = false;
							LogFStatic(L"Send keepalive %s: opened %lu Hz, %u channels, %u bits, tag 0x%04x, default period %lld hns, buffer %u frames, %s",
								guid.c_str(), stream.format->nSamplesPerSec, stream.format->nChannels,
								stream.format->wBitsPerSample, stream.format->wFormatTag, stream.defaultPeriod,
								stream.bufferFrames, stream.dither ? L"dither" : L"zeros");
							hr = stream.run(stopEvent.get());
						}
					}
				}
				// All stream resources and COM are gone before the retry wait.
				// Device invalidation (including format changes), service loss,
				// timeouts and all other failed calls use this same reopen path.
				if (FAILED(hr) && (!lost || hr != lastFailure))
				{
					LogFStatic(L"Send keepalive %s: lost (0x%08lx), retrying", guid.c_str(), hr);
					lastFailure = hr;
					lost = true;
				}
				if (stop.stop_requested())
					break;
				const DWORD waited = WaitForSingleObject(stopEvent.get(), 1000);
				if (waited == WAIT_OBJECT_0)
					break;
				if (waited != WAIT_TIMEOUT)
				{
					LogFStatic(L"Send keepalive %s: gave up waiting to retry (error %lu)", guid.c_str(), GetLastError());
					return;
				}
			}
			LogFStatic(L"Send keepalive %s: stopped", guid.c_str());
		}
		catch (const std::exception&)
		{
			LogFStatic(L"Send keepalive %s: gave up after a worker exception", guid.c_str());
		}
	}

	const wchar_t* closeReason(eapo::host::TailCloseReason reason)
	{
		switch (reason)
		{
		case eapo::host::TailCloseReason::Quiet:
			return L"quiet";
		case eapo::host::TailCloseReason::Unpublished:
			return L"no tail section";
		case eapo::host::TailCloseReason::Cap:
			return L"60 s limit";
		default:
			return L"unknown";
		}
	}

	void tail(std::stop_token stop, const std::wstring& guid)
	{
		try
		{
			winutil::UniqueHandle stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
			if (!stopEvent)
			{
				LogFStatic(L"Tail keepalive %s: gave up creating stop event (error %lu)", guid.c_str(), GetLastError());
				return;
			}
			std::stop_callback onStop(stop, [&] { SetEvent(stopEvent.get()); });
			winutil::ComApartment apartment(COINIT_MULTITHREADED);
			if (FAILED(apartment.status()))
			{
				LogFStatic(L"Tail keepalive %s: gave up initializing COM (0x%08lx)", guid.c_str(), apartment.status());
				return;
			}

			wchar_t mappingName[eapo::ipc::tail::kMappingNameCapacity];
			if (!eapo::ipc::tail::mappingNameFor(mappingName, eapo::ipc::tail::kMappingPrefix, guid.c_str()))
			{
				LogFStatic(L"Tail keepalive %s: gave up making the tail section name", guid.c_str());
				return;
			}
			eapo::ipc::tail::Reader reader(mappingName);
			eapo::host::TailKeepalivePolicy policy;
			std::unique_ptr<eapo::host::AppSessions> sessions;
			std::unique_ptr<RenderStream> stream;
			bool otherActive = false;
			std::uint32_t lastSessionQuery = eapo::ipc::tail::nowMs() - 500;
			ULONGLONG nextSessionOpen = 0;
			ULONGLONG nextStreamOpen = 0;
			HRESULT lastSessionFailure = S_OK;
			HRESULT lastStreamFailure = S_OK;
			bool sessionLost = false;
			bool streamLost = false;

			while (!stop.stop_requested())
			{
				bool queryImmediately = false;
				ULONGLONG tick = GetTickCount64();
				if (!sessions && tick >= nextSessionOpen)
				{
					auto candidate = std::make_unique<eapo::host::AppSessions>();
					const HRESULT hr = candidate->open(guid);
					if (SUCCEEDED(hr))
					{
						sessions = std::move(candidate);
						sessionLost = false;
						lastSessionQuery = eapo::ipc::tail::nowMs() - 500;
						queryImmediately = true;
					}
					else
					{
						if (!sessionLost || hr != lastSessionFailure)
							LogFStatic(L"Tail keepalive %s: cannot watch application sessions (0x%08lx), retrying", guid.c_str(), hr);
						lastSessionFailure = hr;
						sessionLost = true;
						nextSessionOpen = tick + 1000;
					}
				}

				HANDLE events[3] = {stopEvent.get(), nullptr, nullptr};
				DWORD count = 1;
				DWORD sessionIndex = MAXDWORD;
				DWORD streamIndex = MAXDWORD;
				if (sessions)
				{
					sessionIndex = count;
					events[count++] = sessions->changed();
				}
				if (stream)
				{
					streamIndex = count;
					events[count++] = stream->event.get();
				}
				const DWORD timeout = queryImmediately ? 0 : (stream ? 100 : 1000);
				const DWORD waited = WaitForMultipleObjects(count, events, FALSE, timeout);
				if (waited == WAIT_OBJECT_0)
					break;
				if (waited == WAIT_FAILED)
				{
					LogFStatic(L"Tail keepalive %s: gave up waiting (error %lu)", guid.c_str(), GetLastError());
					return;
				}
				const bool sessionsChanged = sessionIndex != MAXDWORD && waited == WAIT_OBJECT_0 + sessionIndex;
				const bool streamReady = streamIndex != MAXDWORD && waited == WAIT_OBJECT_0 + streamIndex;
				if (waited != WAIT_TIMEOUT && !sessionsChanged && !streamReady)
				{
					LogFStatic(L"Tail keepalive %s: gave up after an unexpected wait result %lu", guid.c_str(), waited);
					return;
				}

				tick = GetTickCount64();
				if (streamReady)
				{
					const HRESULT hr = stream->pump();
					if (FAILED(hr))
					{
						LogFStatic(L"Tail keepalive %s: stream pump failed (0x%08lx), retrying", guid.c_str(), hr);
						lastStreamFailure = hr;
						streamLost = true;
						stream.reset();
						nextStreamOpen = tick + 1000;
					}
				}

				const std::uint32_t now = eapo::ipc::tail::nowMs();
				if (sessions && (queryImmediately || sessionsChanged || now - lastSessionQuery >= 500))
				{
					bool active = false;
					const HRESULT hr = sessions->otherActive(active);
					lastSessionQuery = now;
					if (SUCCEEDED(hr))
					{
						otherActive = active;
						sessionLost = false;
					}
					else
					{
						if (!sessionLost || hr != lastSessionFailure)
							LogFStatic(L"Tail keepalive %s: lost application sessions (0x%08lx), retrying", guid.c_str(), hr);
						lastSessionFailure = hr;
						sessionLost = true;
						otherActive = false;
						sessions.reset();
						nextSessionOpen = tick + 1000;
					}
				}

				const eapo::host::TailAction action = policy.step(stream != nullptr, otherActive, now, reader.read());
				if (action == eapo::host::TailAction::Open && tick >= nextStreamOpen)
				{
					auto candidate = std::make_unique<RenderStream>();
					const HRESULT hr = candidate->open(guid);
					if (SUCCEEDED(hr))
					{
						stream = std::move(candidate);
						streamLost = false;
						LogFStatic(L"Tail keepalive %s: opened %lu Hz, %u channels, %u bits, tag 0x%04x, default period %lld hns, buffer %u frames, %s because another application plays",
							guid.c_str(), stream->format->nSamplesPerSec, stream->format->nChannels,
							stream->format->wBitsPerSample, stream->format->wFormatTag, stream->defaultPeriod,
							stream->bufferFrames, stream->dither ? L"dither" : L"zeros");
					}
					else
					{
						if (!streamLost || hr != lastStreamFailure)
							LogFStatic(L"Tail keepalive %s: could not open stream (0x%08lx), retrying", guid.c_str(), hr);
						lastStreamFailure = hr;
						streamLost = true;
						nextStreamOpen = tick + 1000;
					}
				}
				else if (action == eapo::host::TailAction::Close)
				{
					LogFStatic(L"Tail keepalive %s: closed %lu ms after the last application stopped (%s)", guid.c_str(),
						policy.lastDrainMs(), closeReason(policy.lastCloseReason()));
					stream.reset();
				}
			}
		}
		catch (const std::exception&)
		{
			LogFStatic(L"Tail keepalive %s: gave up after a worker exception", guid.c_str());
		}
	}

	enum class KeepaliveMode
	{
		Always,
		Tail
	};

	struct Worker
	{
		KeepaliveMode mode = KeepaliveMode::Always;
		std::jthread thread;
	};

	// Each worker counts as one unit of host activity from the moment it is
	// created until it has been joined, so a host never idles out while it
	// keeps an endpoint running.
	struct Workers
	{
		explicit Workers(eapo::asio::HostActivity& hostActivity)
			: activity(hostActivity)
		{
		}

		~Workers()
		{
			for (auto& entry : threads)
				entry.second.thread.request_stop();
			while (!threads.empty())
			{
				threads.erase(threads.begin());
				activity.finished();
			}
		}

		eapo::asio::HostActivity& activity;
		std::map<std::wstring, Worker> threads;
	};

	void supervise(std::stop_token stop, eapo::asio::HostActivity& activity, const IRegistry& registry)
	{
		try
		{
			winutil::ComApartment apartment(COINIT_MULTITHREADED);
			if (FAILED(apartment.status()))
			{
				LogFStatic(L"Keepalive: supervisor gave up initializing COM (0x%08lx)", apartment.status());
				return;
			}
			winutil::UniqueHandle stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr));
			if (!stopEvent)
			{
				LogFStatic(L"Keepalive: supervisor gave up creating stop event (error %lu)", GetLastError());
				return;
			}
			std::stop_callback onStop(stop, [&] { SetEvent(stopEvent.get()); });
			Workers workers(activity);
			while (!stop.stop_requested())
			{
				// A fresh key/event pair each pass cancels an outstanding watch
				// on timeout, avoiding duplicate RegNotify waits. Arm BEFORE the
				// snapshot so a change during enumeration cannot be missed. Close
				// the key before its event, including when the tree is deleted.
				winutil::UniqueHandle changed(CreateEventW(nullptr, FALSE, FALSE, nullptr));
				winutil::UniqueRegistryKey key;
				bool armed = false;
				if (changed)
				{
					try
					{
						key = WindowsRegistry::openKey(childApoPath, KEY_NOTIFY | KEY_WOW64_64KEY);
						armed = RegNotifyChangeKeyValue(key.get(), TRUE,
							REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, changed.get(), TRUE) == ERROR_SUCCESS;
					}
					catch (const RegistryError&)
					{
						// Missing or inaccessible tree: the periodic scan still runs.
					}
				}

				std::map<std::wstring, KeepaliveMode> wanted;
				for (const std::wstring& guid : receivingEndpoints(registry))
					wanted.emplace(guid, KeepaliveMode::Always);
				for (const std::wstring& guid : tailEndpoints(registry))
					wanted.emplace(guid, KeepaliveMode::Tail);
				for (auto it = workers.threads.begin(); it != workers.threads.end();)
				{
					const auto wantedIt = wanted.find(it->first);
					if (wantedIt == wanted.end() || wantedIt->second != it->second.mode)
					{
						it = workers.threads.erase(it);
						activity.finished();
					}
					else
						++it;
				}
				for (const auto& entry : wanted)
				{
					if (stop.stop_requested())
						break;
					if (!workers.threads.contains(entry.first))
					{
						const std::wstring guid = entry.first;
						std::jthread worker = entry.second == KeepaliveMode::Always
							? std::jthread([guid](std::stop_token workerStop) { receive(workerStop, guid); })
							: std::jthread([guid](std::stop_token workerStop) { tail(workerStop, guid); });
						workers.threads.emplace(guid, Worker{entry.second, std::move(worker)});
						activity.started();
					}
				}
				const HANDLE events[] = {stopEvent.get(), changed.get()};
				const DWORD waited = WaitForMultipleObjects(armed ? 2 : 1, events, FALSE, 5000);
				if (waited == WAIT_OBJECT_0)
					break;
				if (waited == WAIT_FAILED)
				{
					LogFStatic(L"Keepalive: supervisor gave up waiting (error %lu)", GetLastError());
					break;
				}
			}
		}
		catch (const std::exception&)
		{
			LogFStatic(L"Keepalive: supervisor gave up after an exception");
		}
	}
}

std::jthread startKeepalive(eapo::asio::HostActivity& activity, const IRegistry& registry)
{
	try
	{
		return std::jthread([&activity, &registry](std::stop_token stop) { supervise(stop, activity, registry); });
	}
	catch (const std::exception&)
	{
		LogFStatic(L"Keepalive: gave up starting supervisor");
		return {};
	}
}
