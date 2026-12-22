/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <memory>
#include <vector>

#include "EqualizerAPOHost/AppSessions.h"
#include "../TestHarness.h"

#include <audioclient.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>

namespace
{
	test::HarnessAccess harness;

	// The part of the Windows audio service the host talks to. It keeps the one
	// behaviour that matters here: a session that is asked for while this
	// process holds its control leaves a record behind (AppSessions.cpp).
	class FakeSession final : public IAudioSessionControl2
	{
	public:
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override
		{
			*object = nullptr;
			if (iid != __uuidof(IUnknown) && iid != __uuidof(IAudioSessionControl) && iid != __uuidof(IAudioSessionControl2))
				return E_NOINTERFACE;
			*object = static_cast<IAudioSessionControl2*>(this);
			AddRef();
			return S_OK;
		}
		ULONG STDMETHODCALLTYPE AddRef() override { return ++held; }
		ULONG STDMETHODCALLTYPE Release() override { return --held; }
		HRESULT STDMETHODCALLTYPE GetState(AudioSessionState* value) override
		{
			if (!answers)
				return AUDCLNT_E_SERVICE_NOT_RUNNING;
			*value = state;
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE RegisterAudioSessionNotification(IAudioSessionEvents*) override { registered++; return S_OK; }
		HRESULT STDMETHODCALLTYPE UnregisterAudioSessionNotification(IAudioSessionEvents*) override { registered--; return S_OK; }
		HRESULT STDMETHODCALLTYPE GetProcessId(DWORD* value) override { *value = process; return S_OK; }

		HRESULT STDMETHODCALLTYPE GetDisplayName(LPWSTR*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetDisplayName(LPCWSTR, LPCGUID) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetIconPath(LPWSTR*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetIconPath(LPCWSTR, LPCGUID) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetGroupingParam(GUID*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE SetGroupingParam(LPCGUID, LPCGUID) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetSessionIdentifier(LPWSTR*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetSessionInstanceIdentifier(LPWSTR*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE IsSystemSoundsSession() override { return S_FALSE; }
		HRESULT STDMETHODCALLTYPE SetDuckingPreference(BOOL) override { return E_NOTIMPL; }

		AudioSessionState state = AudioSessionStateInactive;
		DWORD process = 1;
		bool answers = true;
		int registered = 0;
		ULONG held = 0;
	};

	class FakeManager final : public IAudioSessionManager2, public IAudioSessionEnumerator
	{
	public:
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override { *object = nullptr; return E_NOINTERFACE; }
		ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
		ULONG STDMETHODCALLTYPE Release() override { return 1; }
		HRESULT STDMETHODCALLTYPE GetSessionEnumerator(IAudioSessionEnumerator** enumerator) override
		{
			if (!serviceRuns)
				return AUDCLNT_E_SERVICE_NOT_RUNNING;
			enumerations++;
			for (const auto& session : sessions)
				leftBehind += session->held != 0 ? 1 : 0;
			*enumerator = this;
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE GetCount(int* count) override { *count = static_cast<int>(sessions.size()); return S_OK; }
		HRESULT STDMETHODCALLTYPE GetSession(int index, IAudioSessionControl** control) override
		{
			*control = sessions[static_cast<size_t>(index)].get();
			(*control)->AddRef();
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE RegisterSessionNotification(IAudioSessionNotification* value) override { created = value; return S_OK; }
		HRESULT STDMETHODCALLTYPE UnregisterSessionNotification(IAudioSessionNotification*) override { created = nullptr; return S_OK; }

		HRESULT STDMETHODCALLTYPE GetAudioSessionControl(LPCGUID, DWORD, IAudioSessionControl**) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE GetSimpleAudioVolume(LPCGUID, DWORD, ISimpleAudioVolume**) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE RegisterDuckNotification(LPCWSTR, IAudioVolumeDuckNotification*) override { return E_NOTIMPL; }
		HRESULT STDMETHODCALLTYPE UnregisterDuckNotification(IAudioVolumeDuckNotification*) override { return E_NOTIMPL; }

		FakeSession& add(AudioSessionState state, DWORD process = 1)
		{
			sessions.push_back(std::make_unique<FakeSession>());
			sessions.back()->state = state;
			sessions.back()->process = process;
			if (created != nullptr)
				created->OnSessionCreated(sessions.back().get());
			return *sessions.back();
		}

		std::vector<std::unique_ptr<FakeSession>> sessions;
		IAudioSessionNotification* created = nullptr;
		bool serviceRuns = true;
		int enumerations = 0;
		int leftBehind = 0;
	};

	bool otherActive(eapo::host::AppSessions& watched, HRESULT expected = S_OK)
	{
		bool active = true;
		const HRESULT hr = watched.otherActive(active);
		harness.expectEqual(hr, expected, "the query answers as the service does");
		return active;
	}
}

TEST_CASE(AppSessionsTests, testWatchingForDaysLeavesNothingInTheAudioService)
{
	FakeManager manager;
	const FakeSession& system = manager.add(AudioSessionStateInactive);
	FakeSession& player = manager.add(AudioSessionStateInactive);
	{
		eapo::host::AppSessions watched;
		harness.expectEqual(watched.open(&manager), S_OK, "the endpoint is watched");
		for (int second = 0; second < 1000; second++)
			harness.expectFalse(otherActive(watched), "nothing plays");
		harness.expectEqual(manager.leftBehind, 0, "no session is asked for while one is held");
		harness.expect(manager.enumerations <= 2, "the list is read once, not at every query");
		harness.expectEqual(player.registered, 1, "each session is registered once");

		player.state = AudioSessionStateActive;
		harness.expect(otherActive(watched), "a held session that starts playing is seen");
		player.state = AudioSessionStateInactive;

		FakeSession& late = manager.add(AudioSessionStateActive);
		harness.expect(otherActive(watched), "a session created later is seen without a new list");
		late.state = AudioSessionStateExpired;
		harness.expectFalse(otherActive(watched), "an expired session no longer counts");
		harness.expectEqual(late.held, ULONG(0), "and is let go");
		harness.expectEqual(late.registered, 0, "with its notification");
		harness.expectEqual(manager.leftBehind, 0, "still nothing is left in the service");
	}
	harness.expectEqual(system.held + player.held, ULONG(0), "closing lets every session go");
	harness.expectEqual(system.registered + player.registered, 0, "and unregisters it");
}

TEST_CASE(AppSessionsTests, testFirstQuerySeesEverySession)
{
	// Both outlive the watcher, which unregisters from the last one it opened.
	FakeManager manager;
	FakeManager own;
	manager.add(AudioSessionStateActive);
	eapo::host::AppSessions watched;
	harness.expectEqual(watched.open(&manager), S_OK, "the endpoint is watched");
	// Created before the first query: known from the callback alone.
	manager.add(AudioSessionStateInactive);
	harness.expect(otherActive(watched), "the session that was there from the start is in the list as well");

	own.add(AudioSessionStateActive, GetCurrentProcessId());
	harness.expectEqual(watched.open(&own), S_OK, "another endpoint is watched");
	harness.expectFalse(otherActive(watched), "the host's own stream is not another application");
}

TEST_CASE(AppSessionsTests, testLostAudioServiceIsReported)
{
	FakeManager manager;
	FakeSession& player = manager.add(AudioSessionStateActive);
	eapo::host::AppSessions watched;
	harness.expectEqual(watched.open(&manager), S_OK, "the endpoint is watched");
	harness.expect(otherActive(watched), "the player is active");
	player.answers = false;
	manager.serviceRuns = false;
	harness.expectFalse(otherActive(watched, AUDCLNT_E_SERVICE_NOT_RUNNING), "a stopped service is reported, not taken for silence");
	harness.expectEqual(player.held, ULONG(0), "the dead session is let go");
}
