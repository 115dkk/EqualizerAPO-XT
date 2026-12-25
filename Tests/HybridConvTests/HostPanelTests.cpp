/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The engine host's plug-in UI thread, and the editor panel it serves over the
	edit pipe. Every window here is off screen and never activated, and input is
	posted to it: a person may be using this PC.
*/

#include <atomic>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../TestHarness.h"
#include "asio/HostUiThread.h"
#include "platform/windows/Win32Resource.h"

namespace
{
using eapo::asio::HostUiThread;

constexpr DWORD waitMs = 20000;

bool waitFor(const std::function<bool()>& condition)
{
	const ULONGLONG deadline = GetTickCount64() + waitMs;
	while (!condition())
	{
		if (GetTickCount64() >= deadline)
			return false;
		Sleep(5);
	}
	return true;
}

winutil::UniqueHandle makeEvent()
{
	return winutil::UniqueHandle(CreateEventW(nullptr, TRUE, FALSE, nullptr));
}

TEST_CASE(HostUiThreadTests, callsAndPostsRunInTheOrderTheyWereAccepted)
{
	HostUiThread thread;
	harness.require(thread.start(), "the UI thread starts");
	std::string order;
	bool allOnUiThread = true;
	const auto record = [&](char value) {
		order.push_back(value);
		allOnUiThread = allOnUiThread && thread.isUiThread() && HostUiThread::current() == &thread;
	};
	harness.expect(thread.post([&] { record('A'); }), "a post is accepted");
	harness.expect(thread.call([&] { record('B'); }), "a call is accepted");
	harness.expect(thread.post([&] { record('C'); }), "a second post is accepted");
	harness.expect(thread.call([&] { record('D'); }), "a second call is accepted");
	harness.expectEqual(order, std::string("ABCD"), "calls and posts share one order");
	harness.expect(allOnUiThread, "all of it runs on the UI thread");
	harness.expect(!thread.isUiThread() && HostUiThread::current() == nullptr, "the test runs on another thread");
}

TEST_CASE(HostUiThreadTests, aCallFromTheUiThreadRunsInline)
{
	HostUiThread thread;
	harness.require(thread.start(), "the UI thread starts");
	std::string order;
	thread.call([&] {
		thread.post([&] { order.push_back('3'); });
		order.push_back('1');
		thread.call([&] { order.push_back('2'); });
	});
	thread.call([] {});
	harness.expectEqual(order, std::string("123"), "the inner call runs at once and the post waits its turn");
}

TEST_CASE(HostUiThreadTests, stopRunsAcceptedWorkAndRefusesTheRest)
{
	HostUiThread thread;
	harness.expectFalse(thread.post([] {}), "work before the start is refused");
	harness.require(thread.start(), "the UI thread starts");
	const auto entered = makeEvent();
	const auto release = makeEvent();
	std::atomic<int> ran{0};
	thread.post([&] {
		SetEvent(entered.get());
		WaitForSingleObject(release.get(), waitMs);
		++ran;
	});
	harness.expectEqual(WaitForSingleObject(entered.get(), waitMs), static_cast<DWORD>(WAIT_OBJECT_0), "the first post runs");
	thread.post([&] { ++ran; });
	thread.post([&] { ++ran; });
	std::thread stopper([&] { thread.stop(); });
	const bool refused = waitFor([&] { return !thread.post([] {}); });
	SetEvent(release.get());
	stopper.join();
	harness.expect(refused, "work is refused while the thread stops");
	harness.expectEqual(ran.load(), 3, "work accepted before the stop has run");
	harness.expectFalse(thread.call([&] { ++ran; }), "a call after the stop is refused");
	harness.expectFalse(thread.post([&] { ++ran; }), "a post after the stop is refused");
	harness.expectEqual(ran.load(), 3, "refused work never runs");
}

TEST_CASE(HostUiThreadTests, workStillRunsInsideAPluginsModalLoop)
{
	HostUiThread thread;
	harness.require(thread.start(), "the UI thread starts");
	const auto entered = makeEvent();
	bool leave = false;
	bool nestedOutside = true;
	thread.post([&] {
		nestedOutside = thread.insideNestedLoop();
		SetEvent(entered.get());
		MSG message;
		while (!leave && GetMessageW(&message, nullptr, 0, 0) > 0)
			DispatchMessageW(&message);
	});
	harness.require(WaitForSingleObject(entered.get(), waitMs) == WAIT_OBJECT_0, "the modal loop is entered");
	bool nestedInside = false;
	harness.expect(thread.call([&] {
		nestedInside = thread.insideNestedLoop();
		leave = true;
	}), "a call is served inside the modal loop");
	bool nestedAfter = true;
	thread.call([&] { nestedAfter = thread.insideNestedLoop(); });
	harness.expect(!nestedOutside && nestedInside && !nestedAfter,
		"only the work inside the modal loop is reported as nested");
}

TEST_CASE(HostUiThreadTests, stoppingEndsAModalLoop)
{
	HostUiThread thread;
	harness.require(thread.start(), "the UI thread starts");
	const auto entered = makeEvent();
	bool ended = false;
	thread.post([&] {
		SetEvent(entered.get());
		MSG message;
		while (GetMessageW(&message, nullptr, 0, 0) > 0)
			DispatchMessageW(&message);
		// As MessageBox and TrackPopupMenu do for the loop below them.
		PostQuitMessage(0);
		ended = true;
	});
	harness.require(WaitForSingleObject(entered.get(), waitMs) == WAIT_OBJECT_0, "the modal loop is entered");
	thread.stop();
	harness.expect(ended, "the modal loop ended before the thread did");
}

TEST_CASE(HostUiThreadTests, aPluginsOwnQuitMessageDoesNotStopTheThread)
{
	HostUiThread thread;
	harness.require(thread.start(), "the UI thread starts");
	thread.call([] { PostQuitMessage(0); });
	bool ran = false;
	harness.expect(thread.call([&] { ran = true; }) && ran, "work is served after the quit message");
}

TEST_CASE(HostUiThreadTests, workThatThrowsOrFaultsReachesItsCaller)
{
	HostUiThread thread;
	harness.require(thread.start(), "the UI thread starts");
	std::string text;
	try { thread.call([] { throw std::invalid_argument("from the work"); }); }
	catch (const std::invalid_argument& error) { text = error.what(); }
	harness.expectEqual(text, std::string("from the work"), "a C++ exception keeps its type and text");
	int handled = 0;
	thread.call([&] { thread.setFaultHandler([&](unsigned long) { ++handled; }); });
	bool contained = false;
	try { thread.call([] { RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr); }); }
	catch (const std::runtime_error&) { contained = true; }
	harness.expect(contained, "a structured exception ends the call instead of the process");
	bool ran = false;
	harness.expect(thread.call([&] { ran = true; }) && ran, "the thread serves the next call");
	harness.expectEqual(handled, 0, "a fault in work is not reported as a window's fault");
}

LRESULT CALLBACK faultingProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_APP)
		RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
	return DefWindowProcW(window, message, wParam, lParam);
}

TEST_CASE(HostUiThreadTests, aFaultInAWindowProcedureCallsTheRegisteredHandler)
{
	HostUiThread thread;
	harness.require(thread.start(), "the UI thread starts");
	std::atomic<unsigned long> code{0};
	HWND window = nullptr;
	thread.call([&] {
		thread.setFaultHandler([&](unsigned long value) {
			code = value;
			thread.setFaultHandler(nullptr);
		});
		window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
		SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&faultingProc));
	});
	harness.require(PostMessageW(window, WM_APP, 0, 0) != FALSE, "the message is posted");
	harness.expect(waitFor([&] { return code.load() != 0; }), "the fault reaches the handler");
	harness.expectEqual(code.load(), 0xC0000005ul, "the handler receives the fault's code");
	harness.expect(thread.call([&] { DestroyWindow(window); }), "the thread still serves work");
}
}
