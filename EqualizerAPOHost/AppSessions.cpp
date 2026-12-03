/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EqualizerAPOHost/AppSessions.h"

#include <algorithm>
#include <atomic>
#include <new>
#include <vector>

#include <audioclient.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>

#include "platform/windows/ComPtr.h"
#include "platform/windows/EndpointId.h"
#include "platform/windows/Win32Resource.h"

namespace eapo::host
{
	namespace
	{
		// GetProcessId documents this success code but the SDK does not
		// publish its symbolic name in Audioclient.h.
		constexpr HRESULT noSingleProcess = AUDCLNT_SUCCESS(0x00d);

		class SessionNotifications final : public IAudioSessionNotification, public IAudioSessionEvents
		{
		public:
			explicit SessionNotifications(HANDLE changed) noexcept
				: changed_(changed)
			{
			}

			HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override
			{
				if (object == nullptr)
					return E_POINTER;
				*object = nullptr;
				if (iid == __uuidof(IUnknown) || iid == __uuidof(IAudioSessionNotification))
					*object = static_cast<IAudioSessionNotification*>(this);
				else if (iid == __uuidof(IAudioSessionEvents))
					*object = static_cast<IAudioSessionEvents*>(this);
				else
					return E_NOINTERFACE;
				AddRef();
				return S_OK;
			}

			ULONG STDMETHODCALLTYPE AddRef() override
			{
				return references_.fetch_add(1, std::memory_order_relaxed) + 1;
			}

			ULONG STDMETHODCALLTYPE Release() override
			{
				const ULONG remaining = references_.fetch_sub(1, std::memory_order_acq_rel) - 1;
				if (remaining == 0)
					delete this;
				return remaining;
			}

			HRESULT STDMETHODCALLTYPE OnSessionCreated(IAudioSessionControl*) override
			{
				signal();
				return S_OK;
			}

			HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
			HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
			HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float, BOOL, LPCGUID) override { return S_OK; }
			HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float[], DWORD, LPCGUID) override { return S_OK; }
			HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }

			HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState) override
			{
				signal();
				return S_OK;
			}

			HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override
			{
				signal();
				return S_OK;
			}

		private:
			void signal() noexcept
			{
				SetEvent(changed_);
			}

			std::atomic<ULONG> references_{1};
			HANDLE changed_ = nullptr;
		};

		struct RegisteredSession
		{
			winutil::ComPtr<IUnknown> identity;
			winutil::ComPtr<IAudioSessionControl> control;
		};
	}

	struct AppSessions::Impl
	{
		~Impl()
		{
			if (notifications != nullptr)
			{
				for (RegisteredSession& session : sessions)
					session.control->UnregisterAudioSessionNotification(notifications);
				if (managerRegistered)
					manager->UnregisterSessionNotification(notifications);
				notifications->Release();
			}
		}

		winutil::UniqueHandle changedEvent;
		winutil::ComPtr<IMMDeviceEnumerator> deviceEnumerator;
		winutil::ComPtr<IMMDevice> device;
		winutil::ComPtr<IAudioSessionManager2> manager;
		SessionNotifications* notifications = nullptr;
		bool managerRegistered = false;
		std::vector<RegisteredSession> sessions;
	};

	AppSessions::AppSessions() noexcept = default;
	AppSessions::~AppSessions() = default;

	HRESULT AppSessions::open(const std::wstring& endpointGuid)
	{
		impl_.reset();
		std::unique_ptr<Impl> next;
		try
		{
			next = std::make_unique<Impl>();
		}
		catch (const std::bad_alloc&)
		{
			return E_OUTOFMEMORY;
		}

		next->changedEvent.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
		if (!next->changedEvent)
			return HRESULT_FROM_WIN32(GetLastError());
		next->notifications = new (std::nothrow) SessionNotifications(next->changedEvent.get());
		if (next->notifications == nullptr)
			return E_OUTOFMEMORY;

		HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
			__uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(next->deviceEnumerator.put()));
		if (FAILED(hr))
			return hr;
		const std::wstring endpointId = winutil::endpointId(false, endpointGuid);
		hr = next->deviceEnumerator->GetDevice(endpointId.c_str(), next->device.put());
		if (FAILED(hr))
			return hr;
		hr = next->device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
			reinterpret_cast<void**>(next->manager.put()));
		if (FAILED(hr))
			return hr;

		// Initialize one enumerator before registering the create-session
		// callback. Queries below request a fresh enumerator each time.
		winutil::ComPtr<IAudioSessionEnumerator> initial;
		hr = next->manager->GetSessionEnumerator(initial.put());
		if (FAILED(hr))
			return hr;
		int initialCount = 0;
		hr = initial->GetCount(&initialCount);
		if (FAILED(hr))
			return hr;

		hr = next->manager->RegisterSessionNotification(next->notifications);
		if (FAILED(hr))
			return hr;
		next->managerRegistered = true;
		impl_ = std::move(next);
		return S_OK;
	}

	HANDLE AppSessions::changed() const noexcept
	{
		return impl_ ? impl_->changedEvent.get() : nullptr;
	}

	HRESULT AppSessions::otherActive(bool& active)
	{
		active = false;
		if (!impl_ || !impl_->manager)
			return E_UNEXPECTED;

		winutil::ComPtr<IAudioSessionEnumerator> enumerator;
		HRESULT hr = impl_->manager->GetSessionEnumerator(enumerator.put());
		if (FAILED(hr))
			return hr;
		int count = 0;
		hr = enumerator->GetCount(&count);
		if (FAILED(hr))
			return hr;

		bool foundOther = false;
		std::vector<IUnknown*> present;
		present.reserve(static_cast<size_t>((std::max)(count, 0)));
		for (int index = 0; index < count; index++)
		{
			winutil::ComPtr<IAudioSessionControl> control;
			hr = enumerator->GetSession(index, control.put());
			if (FAILED(hr))
				return hr;
			winutil::ComPtr<IUnknown> identity;
			hr = control->QueryInterface(__uuidof(IUnknown), reinterpret_cast<void**>(identity.put()));
			if (FAILED(hr))
				return hr;

			present.push_back(identity.get());
			const bool seen = std::any_of(impl_->sessions.begin(), impl_->sessions.end(), [&](const RegisteredSession& session) {
				return session.identity.get() == identity.get();
			});
			if (!seen)
			{
				hr = control->RegisterAudioSessionNotification(impl_->notifications);
				if (FAILED(hr))
					return hr;
				try
				{
					impl_->sessions.push_back({std::move(identity), control});
				}
				catch (const std::bad_alloc&)
				{
					control->UnregisterAudioSessionNotification(impl_->notifications);
					return E_OUTOFMEMORY;
				}
			}

			AudioSessionState state = AudioSessionStateInactive;
			hr = control->GetState(&state);
			if (FAILED(hr))
				return hr;
			if (state != AudioSessionStateActive)
				continue;

			winutil::ComPtr<IAudioSessionControl2> control2;
			hr = control->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(control2.put()));
			if (FAILED(hr))
			{
				foundOther = true;
				continue;
			}
			DWORD processId = 0;
			hr = control2->GetProcessId(&processId);
			if (FAILED(hr) || hr == noSingleProcess || processId != GetCurrentProcessId())
				foundOther = true;
		}
		// A session the enumeration no longer lists has expired: give its
		// registration back, so a host that stays up for days does not keep
		// one for every process that ever played on the endpoint.
		for (auto it = impl_->sessions.begin(); it != impl_->sessions.end();)
		{
			if (std::find(present.begin(), present.end(), it->identity.get()) == present.end())
			{
				it->control->UnregisterAudioSessionNotification(impl_->notifications);
				it = impl_->sessions.erase(it);
			}
			else
				++it;
		}
		active = foundOther;
		return S_OK;
	}
}
