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
					delete this; // COM only, and not a pattern to copy: docs/CodeRules.md, section 2.
				return remaining;
			}

			// The session enumerator may leave out a session reported here
			// (IAudioSessionEnumerator remarks: an application that wants every
			// session keeps its own list), so this keeps a reference for the
			// owner to take into its list.
			HRESULT STDMETHODCALLTYPE OnSessionCreated(IAudioSessionControl* newSession) override
			{
				if (newSession != nullptr)
				{
					winutil::ComPtr<IAudioSessionControl> kept;
					newSession->AddRef();
					*kept.put() = newSession;
					AcquireSRWLockExclusive(&lock_);
					try
					{
						created_.push_back(std::move(kept));
					}
					catch (...)
					{
						// Out of memory: this session is not watched.
					}
					ReleaseSRWLockExclusive(&lock_);
				}
				signal();
				return S_OK;
			}

			std::vector<winutil::ComPtr<IAudioSessionControl>> takeCreated() noexcept
			{
				std::vector<winutil::ComPtr<IAudioSessionControl>> taken;
				AcquireSRWLockExclusive(&lock_);
				taken.swap(created_);
				ReleaseSRWLockExclusive(&lock_);
				return taken;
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
			SRWLOCK lock_ = SRWLOCK_INIT;
			std::vector<winutil::ComPtr<IAudioSessionControl>> created_;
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

		// Sessions the callback reported and sessions the enumerator lists both
		// go into the one list, and each gets the state notification once.
		HRESULT remember(const winutil::ComPtr<IAudioSessionControl>& control)
		{
			winutil::ComPtr<IUnknown> identity;
			HRESULT hr = control->QueryInterface(__uuidof(IUnknown), reinterpret_cast<void**>(identity.put()));
			if (FAILED(hr))
				return hr;
			const bool seen = std::any_of(sessions.begin(), sessions.end(), [&](const RegisteredSession& session) {
				return session.identity.get() == identity.get();
			});
			if (seen)
				return S_OK;
			hr = control->RegisterAudioSessionNotification(notifications);
			if (FAILED(hr))
				return hr;
			try
			{
				sessions.push_back({std::move(identity), control});
			}
			catch (const std::bad_alloc&)
			{
				control->UnregisterAudioSessionNotification(notifications);
				return E_OUTOFMEMORY;
			}
			return S_OK;
		}

		// Whether another process's session is active. The audio system never
		// expires a control the application holds; an expired session (its last
		// stream released) or one that no longer answers is dropped here, so a
		// host that stays up for days does not keep one for every process that
		// ever played on the endpoint.
		bool checkSessions()
		{
			bool foundOther = false;
			for (auto it = sessions.begin(); it != sessions.end();)
			{
				AudioSessionState state = AudioSessionStateInactive;
				if (FAILED(it->control->GetState(&state)) || state == AudioSessionStateExpired)
				{
					it->control->UnregisterAudioSessionNotification(notifications);
					it = sessions.erase(it);
					continue;
				}
				if (state == AudioSessionStateActive)
				{
					winutil::ComPtr<IAudioSessionControl2> control2;
					DWORD processId = 0;
					const HRESULT queried = it->control->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(control2.put()));
					const HRESULT owner = SUCCEEDED(queried) ? control2->GetProcessId(&processId) : queried;
					if (FAILED(owner) || owner == noSingleProcess || processId != GetCurrentProcessId())
						foundOther = true;
				}
				++it;
			}
			return foundOther;
		}

		// Only ever called while no session control is held. Asking for the
		// sessions while holding the control of one makes the Windows audio
		// service keep another record of that session for this process, about
		// 390 bytes each time, until the process exits (measured on Windows 11
		// build 26300). A host that asked once a second left two million of
		// them, and the audio service then took so long to discard them that it
		// could not be stopped: restarting it, or updating, hung.
		HRESULT enumerate()
		{
			winutil::ComPtr<IAudioSessionEnumerator> enumerator;
			HRESULT hr = manager->GetSessionEnumerator(enumerator.put());
			if (FAILED(hr))
				return hr;
			int count = 0;
			hr = enumerator->GetCount(&count);
			if (FAILED(hr))
				return hr;
			for (int index = 0; index < count; index++)
			{
				winutil::ComPtr<IAudioSessionControl> control;
				hr = enumerator->GetSession(index, control.put());
				if (FAILED(hr))
					return hr;
				hr = remember(control);
				if (FAILED(hr))
					return hr;
			}
			return S_OK;
		}

		winutil::UniqueHandle changedEvent;
		winutil::ComPtr<IAudioSessionManager2> manager;
		SessionNotifications* notifications = nullptr;
		bool managerRegistered = false;
		bool listed = false; // the sessions that were there from the start are in the list
		std::vector<RegisteredSession> sessions;
	};

	AppSessions::AppSessions() noexcept = default;
	AppSessions::~AppSessions() = default;

	HRESULT AppSessions::open(const std::wstring& endpointGuid)
	{
		impl_.reset();
		winutil::ComPtr<IMMDeviceEnumerator> deviceEnumerator;
		HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
			__uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(deviceEnumerator.put()));
		if (FAILED(hr))
			return hr;
		const std::wstring endpointId = winutil::endpointId(false, endpointGuid);
		winutil::ComPtr<IMMDevice> device;
		hr = deviceEnumerator->GetDevice(endpointId.c_str(), device.put());
		if (FAILED(hr))
			return hr;
		winutil::ComPtr<IAudioSessionManager2> manager;
		hr = device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
			reinterpret_cast<void**>(manager.put()));
		if (FAILED(hr))
			return hr;
		return open(manager.get());
	}

	HRESULT AppSessions::open(IAudioSessionManager2* manager)
	{
		impl_.reset();
		if (manager == nullptr)
			return E_POINTER;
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
		manager->AddRef();
		*next->manager.put() = manager;

		// The create-session callback reports nothing until the application has
		// asked for the sessions once. The list itself is read after the callback
		// is registered, by the first otherActive(), so that no session is
		// created unseen between the two.
		winutil::ComPtr<IAudioSessionEnumerator> initial;
		HRESULT hr = next->manager->GetSessionEnumerator(initial.put());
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

		if (!impl_->listed)
		{
			const HRESULT hr = impl_->enumerate();
			if (FAILED(hr))
				return hr;
			impl_->listed = true;
		}
		for (const winutil::ComPtr<IAudioSessionControl>& control : impl_->notifications->takeCreated())
		{
			const HRESULT hr = impl_->remember(control);
			if (FAILED(hr))
				return hr;
		}

		bool foundOther = impl_->checkSessions();
		if (impl_->sessions.empty())
		{
			// Nothing is held, so the sessions may be asked for again. It is also
			// how a stopped audio service or a removed endpoint is noticed: its
			// sessions stop answering, are dropped, and this call then fails.
			const HRESULT hr = impl_->enumerate();
			if (FAILED(hr))
				return hr;
			foundOther = impl_->checkSessions();
		}
		active = foundOther;
		return S_OK;
	}
}
