/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The engine host's plug-in UI thread, and the editor panel it serves over the
	edit pipe. Every window here is off screen and never activated, and input is
	posted to it: a person may be using this PC.
*/

#include <algorithm>
#include <atomic>
#include <functional>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../TestHarness.h"
#include "../Vst3Bundle.h"
#include "HostEditTestClient.h"
#include "Tests/TestVst3Plugin/TestVst3Protocol.h"
#include "asio/HostPanel.h"
#include "Tests/TestDirectory.h"
#include "asio/HostUiThread.h"
#include "asio/VBlankWait.h"
#include "filters/VSTPluginCommand.h"
#include "platform/windows/Win32Resource.h"
#include "platform/windows/WindowsPath.h"
#include "runtime/lifetime/ScopeExit.h"
#include "vst/VSTPluginInstance.h"
#include "vst/VSTPluginLibrary.h"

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

// An object with nothing but a vtable, as long as IDXGIOutput's is up to
// WaitForVBlank. The real dxgi.dll is never touched here.
struct FakeOutput
{
	explicit FakeOutput(HRESULT(STDMETHODCALLTYPE* wait)(IDXGIOutput*))
	{
		vtable[10] = reinterpret_cast<void*>(wait);
	}
	IDXGIOutput& output() { return *reinterpret_cast<IDXGIOutput*>(this); }

	void** table = vtable;
	void* vtable[11] = {};
};

HRESULT STDMETHODCALLTYPE workingWait(IDXGIOutput*) { return S_OK; }
HRESULT STDMETHODCALLTYPE missingWait(IDXGIOutput*) { return E_NOTIMPL; }

TEST_CASE(VBlankWaitTests, onlyAFailingWaitIsReplaced)
{
	using eapo::asio::VBlankWait;
	FakeOutput working(&workingWait);
	harness.expect(eapo::asio::ensureVBlankWait(working.output()) == VBlankWait::Works, "a working wait is kept");
	harness.expect(working.vtable[10] == reinterpret_cast<void*>(&workingWait), "its vtable entry is untouched");

	FakeOutput missing(&missingWait);
	harness.expect(eapo::asio::ensureVBlankWait(missing.output()) == VBlankWait::Replaced, "a missing wait is replaced");
	harness.require(missing.vtable[10] != reinterpret_cast<void*>(&missingWait), "its vtable entry changed");
	harness.expect(std::count(std::begin(missing.vtable), std::end(missing.vtable), nullptr) == 10,
		"no other entry changed");
	using Wait = HRESULT(STDMETHODCALLTYPE*)(IDXGIOutput*);
	const ULONGLONG start = GetTickCount64();
	HRESULT result = E_FAIL;
	for (int frame = 0; frame < 10; ++frame)
		result = reinterpret_cast<Wait>(missing.vtable[10])(&missing.output());
	harness.expect(result == S_OK, "the replacement returns S_OK");
	harness.expect(GetTickCount64() - start >= 100, "and takes about a frame each time");
	harness.expect(eapo::asio::ensureVBlankWait(missing.output()) == VBlankWait::Works, "the replacement counts as working");
}

using namespace test::hostedit;

// Off screen, never activated, input posted to the window under the point.
// Windows gives an ordinary window outside every monitor an empty visible
// region, so it neither paints nor blits; a layered window has a surface of its
// own wherever it is. The fixture's popup is layered for the same reason.
class OffscreenPanels final : public eapo::asio::PanelEnvironment
{
public:
	Placement placement() const override { return {-30000, -30000, WS_EX_NOACTIVATE | WS_EX_LAYERED}; }
	void show(HWND panel) override
	{
		SetLayeredWindowAttributes(panel, 0, 255, LWA_ALPHA);
		ShowWindow(panel, SW_SHOWNOACTIVATE);
		window = panel;
	}
	void deliver(HWND panel, const PanelInput& input, POINT screen) override
	{
		if (heldInput)
			heldInput();
		HWND target = panel;
		POINT client = screen;
		ScreenToClient(target, &client);
		while (true)
		{
			const HWND child = ChildWindowFromPointEx(target, client, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
			if (child == nullptr || child == target)
				break;
			MapWindowPoints(target, child, &client, 1);
			target = child;
		}
		const LPARAM position = MAKELPARAM(client.x, client.y);
		if (input.type == PanelInputType::PointerDown)
			PostMessageW(target, input.value == 0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN, 0, position);
		else if (input.type == PanelInputType::PointerUp)
			PostMessageW(target, input.value == 0 ? WM_LBUTTONUP : WM_RBUTTONUP, 0, position);
	}

	std::atomic<HWND> window{nullptr};
	std::function<void()> heldInput;
};

// The host's own order: the thread and its runner before the server, and away
// again after it.
class PanelHost
{
public:
	explicit PanelHost(test::Harness& harness, uint32_t frameTimeoutMs = HostEditOptions{}.frameTimeoutMs)
	{
		harness.require(thread.start(), "the UI thread starts");
		PluginUiThread::setRunner(&thread);
		server.emplace(&panels, frameTimeoutMs, &thread);
	}
	~PanelHost()
	{
		server.reset();
		PluginUiThread::setRunner(nullptr);
		thread.stop();
	}
	PanelHost(const PanelHost&) = delete;
	PanelHost& operator=(const PanelHost&) = delete;

	HostUiThread thread;
	OffscreenPanels panels;
	std::optional<EditServerFixture> server;
};

// The fixture reads its variables when the module is loaded, so every setting
// has a module copy of its own.
wstring panelBundle(test::Harness& harness, const wchar_t* name)
{
	const wstring path = test::prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
		(wstring(L"HostPanel-") + name).c_str(), name);
	harness.require(!path.empty(), "the panel fixture bundle is assembled");
	return path;
}

EditClient openPanelFixture(test::Harness& harness, PanelHost& host, const wstring& path,
	const wchar_t* mode = L"1")
{
	SetEnvironmentVariableW(L"EAPO_TEST_VST3_PANEL", mode);
	SCOPE_EXIT { SetEnvironmentVariableW(L"EAPO_TEST_VST3_PANEL", nullptr); };
	return openFixture(harness, *host.server, path, {}, ReplyStatus::Ok);
}

Frame request(test::Harness& harness, EditClient& client, RequestKind kind,
	const std::optional<std::vector<uint8_t>>& payload)
{
	return requireExchange(harness, client, static_cast<uint32_t>(kind), payload, "panel request");
}

PanelSize openPanel(test::Harness& harness, EditClient& client, double scale = 1.0)
{
	const Frame reply = request(harness, client, RequestKind::PanelOpen, encodePanelOpenRequest({scale}));
	expectStatus(harness, reply, ReplyStatus::Ok, "PanelOpen succeeds");
	const auto size = decodePanelOpenReply(reply.payload);
	harness.require(size.has_value(), "PanelOpen reply decodes");
	return *size;
}

PanelExchangeReply exchange(test::Harness& harness, EditClient& client, uint32_t wait, uint64_t knownFrame,
	std::vector<PanelInput> inputs = {})
{
	const Frame reply = request(harness, client, RequestKind::PanelExchange,
		encodePanelExchangeRequest({wait, knownFrame, std::move(inputs)}));
	expectStatus(harness, reply, ReplyStatus::Ok, "PanelExchange succeeds");
	auto decoded = decodePanelExchangeReply(reply.payload);
	harness.require(decoded.has_value(), "PanelExchange reply decodes");
	return std::move(*decoded);
}

// What a client keeps: the canvas, with every dirty rectangle copied in.
struct ClientCanvas
{
	void apply(const PanelExchangeReply& reply)
	{
		if (reply.width != width || reply.height != height)
		{
			width = reply.width;
			height = reply.height;
			pixels.assign(static_cast<size_t>(width) * height * 4, 0);
		}
		for (uint32_t y = 0; y < reply.dirtyHeight; ++y)
			std::copy_n(reply.pixels.begin() + static_cast<size_t>(y) * reply.dirtyWidth * 4, reply.dirtyWidth * 4,
				pixels.begin() + (static_cast<size_t>(reply.top + y) * width + reply.left) * 4);
		frame = reply.frame;
		edits = reply.edits;
	}
	bool pixelIs(uint32_t x, uint32_t y, uint8_t red, uint8_t green, uint8_t blue) const
	{
		if (x >= width || y >= height)
			return false;
		const size_t at = (static_cast<size_t>(y) * width + x) * 4;
		return pixels[at] == blue && pixels[at + 1] == green && pixels[at + 2] == red && pixels[at + 3] == 255;
	}

	uint32_t width = 0;
	uint32_t height = 0;
	uint64_t frame = 0;
	uint32_t edits = 0;
	std::vector<uint8_t> pixels;
};

bool exchangeUntil(test::Harness& harness, EditClient& client, ClientCanvas& canvas,
	const std::function<bool()>& condition)
{
	return waitFor([&] {
		canvas.apply(exchange(harness, client, 50, canvas.frame));
		return condition();
	});
}

TEST_CASE(HostPanelTests, aHostWithoutAnEnvironmentRefusesPanelsAndKeepsTheSession)
{
	EditServerFixture fixture;
	EditClient client = openFixture(harness, fixture, pathutil::exeDirectory() + L"\\TestVst2Plugin.dll", {}, ReplyStatus::Ok);
	for (const Frame& reply : {request(harness, client, RequestKind::PanelOpen, encodePanelOpenRequest({1.0})),
		request(harness, client, RequestKind::PanelExchange, encodePanelExchangeRequest({})),
		request(harness, client, RequestKind::PanelClose, encodePanelCloseRequest())})
	{
		expectStatus(harness, reply, ReplyStatus::Unsupported, "a panel request is unsupported");
		harness.expect(decodeFailure(reply.payload) == u"This host cannot show plug-in editors.", "the refusal says why");
	}
	harness.expectEqual(list(harness, client).size(), size_t{2}, "the session still lists parameters");
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, theFirstExchangeReturnsTheWholeEditorAndTheNextOnlyWhatChanged)
{
	PanelHost host(harness);
	EditClient client = openPanelFixture(harness, host, panelBundle(harness, L"PanelView.vst3"));
	const PanelSize size = openPanel(harness, client);
	harness.expect(size.width == 360 && size.height == 220, "PanelOpen returns the size the fixture asks for");

	const PanelExchangeReply first = exchange(harness, client, 0, 0);
	harness.expect(first.width == 360 && first.height == 220 && first.frame == 1, "the first frame is number 1");
	harness.expect(first.left == 0 && first.top == 0 && first.dirtyWidth == 360 && first.dirtyHeight == 220,
		"the first reply carries the whole canvas");
	ClientCanvas canvas;
	canvas.apply(first);
	harness.expect(canvas.pixelIs(180, 110, 200, 40, 40), "the middle has the fixture's color and alpha 255");
	harness.expect(canvas.pixelIs(0, 0, 200, 40, 40) && canvas.pixelIs(359, 219, 200, 40, 40),
		"the editor reaches both corners");

	const ULONGLONG start = GetTickCount64();
	const PanelExchangeReply unchanged = exchange(harness, client, 250, 1);
	const ULONGLONG elapsed = GetTickCount64() - start;
	harness.expect(unchanged.pixels.empty() && unchanged.dirtyWidth == 0 && unchanged.dirtyHeight == 0
		&& unchanged.frame == 1, "an unchanged canvas sends no pixels and keeps its frame number");
	harness.expect(elapsed >= 220 && elapsed < 2000, "the reply waits as long as asked, took " + std::to_string(elapsed) + " ms");

	const PanelExchangeReply again = exchange(harness, client, 0, 0);
	harness.expect(again.frame == 2 && again.dirtyWidth == 360 && again.dirtyHeight == 220,
		"an unknown frame number asks for the whole canvas");
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, aClickChangesThePictureAndTheSavedState)
{
	PanelHost host(harness);
	const wstring path = panelBundle(harness, L"PanelClick.vst3");
	EditClient client = openPanelFixture(harness, host, path);
	openPanel(harness, client);
	ClientCanvas canvas;
	canvas.apply(exchange(harness, client, 0, 0));
	const uint32_t editsBefore = canvas.edits;
	const PanelExchangeReply clicked = exchange(harness, client, 250, canvas.frame,
		{{PanelInputType::PointerDown, 180, 110, 0}, {PanelInputType::PointerUp, 180, 110, 0}});
	canvas.apply(clicked);
	harness.expect(clicked.dirtyWidth > 0 && clicked.dirtyHeight > 0, "the click returns a dirty rectangle");
	harness.expect(exchangeUntil(harness, client, canvas, [&] { return canvas.pixelIs(180, 110, 40, 200, 40); }),
		"the click turns the editor green");
	harness.expect(canvas.edits > editsBefore, "the edit raises the counter");
	const Frame read = request(harness, client, RequestKind::Read, encodeReadRequest());
	expectStatus(harness, read, ReplyStatus::Ok, "Read works while the panel is open");
	const auto body = decodeReadReply(read.payload);
	harness.require(body.has_value(), "Read reply decodes");
	closeSession(harness, client);

	EditClient restored = openFixture(harness, *host.server, path, fromWire(*body), ReplyStatus::Ok);
	const std::vector<Parameter> parameters = list(harness, restored);
	harness.require(!parameters.empty(), "the restored fixture lists its parameters");
	harness.expectNear(parameters[0].value, 0.25, 1.0e-6, "Read returned the state the editor produced");
	closeSession(harness, restored);
}

TEST_CASE(HostPanelTests, aPopupWindowGrowsTheCanvasUntilItCloses)
{
	PanelHost host(harness);
	EditClient client = openPanelFixture(harness, host, panelBundle(harness, L"PanelPopup.vst3"));
	openPanel(harness, client);
	ClientCanvas canvas;
	canvas.apply(exchange(harness, client, 0, 0));
	const std::vector<PanelInput> rightClick = {{PanelInputType::PointerDown, 10, 10, 1}, {PanelInputType::PointerUp, 10, 10, 1}};
	canvas.apply(exchange(harness, client, 250, canvas.frame, rightClick));
	harness.expect(exchangeUntil(harness, client, canvas, [&] { return canvas.pixelIs(410, 30, 40, 40, 200); }),
		"the popup appears beside the editor");
	harness.expect(canvas.width == 460 && canvas.height == 220, "the canvas contains the popup");
	harness.expect(canvas.pixelIs(410, 200, 32, 32, 32), "the area no window covers is dark gray");
	harness.expect(canvas.pixelIs(180, 110, 200, 40, 40), "the editor is still in its place");
	canvas.apply(exchange(harness, client, 250, canvas.frame, rightClick));
	harness.expect(exchangeUntil(harness, client, canvas, [&] { return canvas.width == 360 && canvas.height == 220; }),
		"the canvas shrinks back when the popup closes");
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, aTranslucentPopupIsBlendedOverWhatIsBelowIt)
{
	PanelHost host(harness);
	EditClient client = openPanelFixture(harness, host, panelBundle(harness, L"PanelAlpha.vst3"), L"alpha");
	openPanel(harness, client);
	ClientCanvas canvas;
	canvas.apply(exchange(harness, client, 0, 0));
	canvas.apply(exchange(harness, client, 250, canvas.frame, {{PanelInputType::PointerDown, 10, 10, 1}}));
	// Premultiplied 20,20,100 at alpha 128 over the 32,32,32 of the empty canvas.
	harness.expect(exchangeUntil(harness, client, canvas, [&] { return canvas.pixelIs(410, 30, 36, 36, 116); }),
		"the popup lets the canvas through");
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, aFractionalScaleKeepsTheEditorsExactPhysicalSize)
{
	PanelHost host(harness);
	EditClient client = openPanelFixture(harness, host, panelBundle(harness, L"PanelScale.vst3"));
	// 220 / 1.75 rounds to 126, and 126 * 1.75 to 221.
	const PanelSize size = openPanel(harness, client, 1.75);
	harness.expect(size.width == 360 && size.height == 220, "the panel is as large as the editor's own window");
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, aPluginWithoutAnEditorIsRefusedAndTheSessionGoesOn)
{
	PanelHost host(harness);
	EditClient client = openFixture(harness, *host.server, pathutil::exeDirectory() + L"\\TestVst2Plugin.dll", {}, ReplyStatus::Ok);
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		const Frame reply = request(harness, client, RequestKind::PanelOpen, encodePanelOpenRequest({1.0}));
		expectStatus(harness, reply, ReplyStatus::Unsupported, "a plug-in without an editor is unsupported");
		harness.expect(decodeFailure(reply.payload) == u"The plug-in has no editor of its own.", "the refusal says why");
	}
	expectStatus(harness, request(harness, client, RequestKind::PanelExchange, encodePanelExchangeRequest({})),
		ReplyStatus::NotOpen, "there is no panel to exchange with");
	harness.expectEqual(list(harness, client).size(), size_t{2}, "the session still lists parameters");
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, onePanelPerHostUntilItsSessionLeaves)
{
	PanelHost host(harness);
	const wstring path = panelBundle(harness, L"PanelOwner.vst3");
	EditClient first = openPanelFixture(harness, host, path);
	EditClient second = openPanelFixture(harness, host, path);
	openPanel(harness, first);
	expectStatus(harness, request(harness, first, RequestKind::PanelOpen, encodePanelOpenRequest({1.0})),
		ReplyStatus::BadRequest, "a session opens one panel only");
	const Frame refused = request(harness, second, RequestKind::PanelOpen, encodePanelOpenRequest({1.0}));
	expectStatus(harness, refused, ReplyStatus::Unsupported, "another session is refused meanwhile");
	harness.expect(decodeFailure(refused.payload) == u"Another plug-in editor is open.", "old clients recognize the refusal");
	expectStatus(harness, requireExchange(harness, second, 10, encodeEmptyPayload(), "enable extended statuses"),
		ReplyStatus::Ok, "the client can opt in to extended statuses");
	const Frame busy = request(harness, second, RequestKind::PanelOpen, encodePanelOpenRequest({1.0}));
	harness.expectEqual(busy.kindOrStatus, uint32_t{5}, "the host identifies a busy editor by status");
	const HWND window = host.panels.window;
	first.close();
	harness.require(host.server->waitForSessions(1, waitMs), "the first session ends");
	harness.expect(!IsWindow(window), "its window is gone");
	openPanel(harness, second);
	expectStatus(harness, request(harness, second, RequestKind::PanelClose, encodePanelCloseRequest()),
		ReplyStatus::Ok, "PanelClose succeeds");
	expectStatus(harness, request(harness, second, RequestKind::PanelClose, encodePanelCloseRequest()),
		ReplyStatus::NotOpen, "a closed panel cannot be closed again");
	openPanel(harness, second);
	harness.expect(exchange(harness, second, 0, 7).frame == 1, "a reopened panel counts its frames from 1");
	closeSession(harness, second);
}

TEST_CASE(HostPanelTests, anAudioInstanceAndAPanelOfOneModuleShareTheThread)
{
	SetEnvironmentVariableW(L"EAPO_TEST_VST3_UI_THREAD_BOUND", L"1");
	SCOPE_EXIT { SetEnvironmentVariableW(L"EAPO_TEST_VST3_UI_THREAD_BOUND", nullptr); };
	PanelHost host(harness);
	const wstring path = panelBundle(harness, L"PanelBound.vst3");
	SetEnvironmentVariableW(L"EAPO_TEST_VST3_PANEL", L"1");
	const auto loaded = VSTPluginLibrary::load(path);
	SetEnvironmentVariableW(L"EAPO_TEST_VST3_PANEL", nullptr);
	harness.require(loaded.succeeded(), "the thread-bound fixture loads");
	const auto counters = reinterpret_cast<testvst3::ReadUiThreadCounters>(
		GetProcAddress(GetModuleHandleW(L"PanelBound.vst3"), testvst3::uiThreadCountersExport));
	harness.require(counters != nullptr, "thread counters are exported");
	VSTPluginInstancePtr audio;
	bool initialized = false;
	std::thread stream([&] {
		audio = VSTPluginInstance::create(loaded.library, VSTPluginInstance::ProcessLevel::Realtime);
		initialized = audio && audio->initialize();
	});
	stream.join();
	harness.expect(initialized, "the audio instance comes up first, on another thread");
	EditClient client = openPanelFixture(harness, host, path);
	openPanel(harness, client);
	ClientCanvas canvas;
	canvas.apply(exchange(harness, client, 0, 0));
	harness.expect(canvas.pixelIs(180, 110, 200, 40, 40), "the panel shows the editor");
	closeSession(harness, client);
	harness.require(host.server->waitForSessions(0, waitMs), "the session ends");
	std::thread retire([&] { audio.reset(); });
	retire.join();
	host.thread.call([] {});
	testvst3::UiThreadCounters measured;
	counters(&measured);
	harness.expectEqual(measured.attachViolations, uint32_t{0}, "the editor attaches on the module's thread");
	harness.expectEqual(measured.initializeViolations + measured.terminateViolations + measured.releaseViolations,
		uint32_t{0}, "both instances live and die on the module's thread");
	harness.expectEqual(measured.liveComponents, uint32_t{0}, "both instances are gone");
}

TEST_CASE(HostPanelTests, stoppingTheServerTakesAnOpenPanelDown)
{
	PanelHost host(harness);
	EditClient client = openPanelFixture(harness, host, panelBundle(harness, L"PanelStop.vst3"));
	openPanel(harness, client);
	const HWND window = host.panels.window;
	harness.expect(IsWindow(window) != FALSE, "the panel has a window");
	host.server.reset();
	harness.expect(!IsWindow(window), "the window is gone with the server");
}

TEST_CASE(HostPanelTests, aSessionThatLeavesInsideTheEditorsModalLoopEndsItFirst)
{
	PanelHost host(harness);
	EditClient client = openPanelFixture(harness, host, panelBundle(harness, L"PanelModal.vst3"));
	openPanel(harness, client);
	const HWND window = host.panels.window;
	// Stands in for a plug-in's message box: a modal loop that ends when a
	// dialog window is closed.
	const auto entered = makeEvent();
	std::atomic<bool> panelOutlivedLoop{false};
	host.thread.post([&] {
		const HWND dialog = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"#32770", L"", WS_POPUP,
			-30000, -29000, 50, 50, nullptr, nullptr, nullptr, nullptr);
		ShowWindow(dialog, SW_SHOWNOACTIVATE);
		SetEvent(entered.get());
		MSG message;
		while (GetMessageW(&message, nullptr, 0, 0) > 0)
		{
			if (message.hwnd == dialog && message.message == WM_CLOSE)
				break;
			DispatchMessageW(&message);
		}
		panelOutlivedLoop = IsWindow(window) != FALSE;
		DestroyWindow(dialog);
	});
	harness.require(WaitForSingleObject(entered.get(), waitMs) == WAIT_OBJECT_0, "the modal loop is entered");
	expectStatus(harness, request(harness, client, RequestKind::PanelClose, encodePanelCloseRequest()),
		ReplyStatus::Ok, "PanelClose succeeds");
	harness.expect(panelOutlivedLoop, "the panel stays until the loop below has returned");
	harness.expect(!IsWindow(window), "and is gone afterwards");
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, openingMayOutlastARegularEditFrame)
{
	test::TestDirectory files(L"SlowEditOpen");
	const auto path = files.trackFile(L"TestVst2Plugin.SlowLoad750.dll");
	harness.require(CopyFileW((pathutil::exeDirectory() + L"\\TestVst2Plugin.dll").c_str(), path.c_str(), FALSE) != FALSE,
		"the slow-loading VST2 fixture is staged");
	PanelHost host(harness, 250);
	EditClient client = openFixture(harness, *host.server, path, {}, ReplyStatus::Ok);
	closeSession(harness, client);
}

TEST_CASE(HostPanelTests, aBlockedInputLosesOnlyItsSession)
{
	const auto release = makeEvent();
	std::atomic<bool> inputReturned{false};
	PanelHost host(harness, 1000);
	SCOPE_EXIT { SetEvent(release.get()); };
	const auto path = panelBundle(harness, L"PanelSlowInput.vst3");
	EditClient client = openPanelFixture(harness, host, path);
	const auto queuedPath = panelBundle(harness, L"PanelWaitingForInput.vst3");
	EditClient queued = openPanelFixture(harness, host, queuedPath);
	openPanel(harness, client);
	const HWND window = host.panels.window;
	host.thread.call([&] {
		host.panels.heldInput = [&] {
			WaitForSingleObject(release.get(), 5000);
			inputReturned.store(true);
		};
	});
	const Frame reply = request(harness, client, RequestKind::PanelExchange,
		encodePanelExchangeRequest({0, 0, {{PanelInputType::PointerDown, 180, 110, 0}}}));
	expectStatus(harness, reply, ReplyStatus::PluginFailed, "a stalled UI call expires with the request");
	expectStatus(harness, request(harness, queued, RequestKind::Read, encodeReadRequest()),
		ReplyStatus::PluginFailed, "a request waiting behind another session also expires");
	harness.expect(!inputReturned.load(), "the reply arrives while the UI is still blocked");
	expectStatus(harness, request(harness, client, RequestKind::PanelClose, encodePanelCloseRequest()),
		ReplyStatus::NotOpen, "the session goes on answering without its plug-in");
	closeSession(harness, client);
	closeSession(harness, queued);
	harness.expect(host.server->waitForSessions(0), "the worker can leave while input is still blocked");
	SetEvent(release.get());
	host.thread.call([] {});
	harness.expect(!IsWindow(window), "the late input abandons the panel on the UI thread");
	EditClient retry = openFixture(harness, *host.server, path, {}, ReplyStatus::PluginFailed);
	closeSession(harness, retry);
	EditClient unaffected = openPanelFixture(harness, host, queuedPath);
	closeSession(harness, unaffected);
}

TEST_CASE(HostPanelTests, anEditorThatNeverLeavesItsModalLoopIsAbandoned)
{
	PanelHost host(harness);
	EditClient client = openPanelFixture(harness, host, panelBundle(harness, L"PanelStuck.vst3"));
	openPanel(harness, client);
	const HWND window = host.panels.window;
	const auto entered = makeEvent();
	bool leave = false;
	host.thread.post([&] {
		SetEvent(entered.get());
		MSG message;
		while (!leave && GetMessageW(&message, nullptr, 0, 0) > 0)
			DispatchMessageW(&message);
	});
	harness.require(WaitForSingleObject(entered.get(), waitMs) == WAIT_OBJECT_0, "the modal loop is entered");
	expectStatus(harness, request(harness, client, RequestKind::PanelClose, encodePanelCloseRequest()),
		ReplyStatus::PluginFailed, "PanelClose gives up on the plug-in");
	harness.expect(!IsWindow(window), "the panel window is gone all the same");
	expectStatus(harness, request(harness, client, RequestKind::Read, encodeReadRequest()),
		ReplyStatus::PluginFailed, "the session has no plug-in any more");
	closeSession(harness, client);
	host.thread.call([&] { leave = true; });

	EditClient next = openPanelFixture(harness, host, panelBundle(harness, L"PanelAfterStuck.vst3"));
	openPanel(harness, next);
	harness.expectEqual(exchange(harness, next, 0, 0).frame, uint64_t{1}, "a new session gets its panel");
	closeSession(harness, next);
}

#ifndef __SANITIZE_ADDRESS__
TEST_CASE(HostPanelTests, aFaultWhileTheEditorOpensEndsTheSessionsPluginOnly)
{
	PanelHost host(harness);
	const wstring path = pathutil::exeDirectory() + L"\\TestVst2Plugin.dll";
	SetEnvironmentVariableW(L"EAPO_TEST_VST_METADATA", L"editor");
	SCOPE_EXIT { SetEnvironmentVariableW(L"EAPO_TEST_VST_METADATA", nullptr); };
	EditClient failed = openFixture(harness, *host.server, path, L" Gain 0.625", ReplyStatus::Ok);
	SetEnvironmentVariableW(L"EAPO_TEST_VST_METADATA", nullptr);
	expectStatus(harness, request(harness, failed, RequestKind::PanelOpen, encodePanelOpenRequest({1.0})),
		ReplyStatus::PluginFailed, "the fault answers PluginFailed");
	expectStatus(harness, request(harness, failed, RequestKind::List, encodeListRequest()),
		ReplyStatus::PluginFailed, "the session has no plug-in any more");
	harness.expect(!IsWindow(host.panels.window), "the panel window is gone");
	closeSession(harness, failed);

	EditClient healthy = openPanelFixture(harness, host, panelBundle(harness, L"PanelAfterFault.vst3"));
	openPanel(harness, healthy);
	harness.expectEqual(exchange(harness, healthy, 0, 0).frame, uint64_t{1}, "a new session gets its panel");
	closeSession(harness, healthy);
}

TEST_CASE(HostPanelTests, aFaultInTheEditorsWindowEndsTheSessionsPluginOnly)
{
	PanelHost host(harness);
	EditClient failed = openPanelFixture(harness, host, panelBundle(harness, L"PanelFault.vst3"), L"fault");
	openPanel(harness, failed);
	ClientCanvas canvas;
	canvas.apply(exchange(harness, failed, 0, 0));
	const HWND window = host.panels.window;
	expectStatus(harness, request(harness, failed, RequestKind::PanelExchange,
		encodePanelExchangeRequest({250, canvas.frame, {{PanelInputType::PointerDown, 180, 110, 0}}})),
		ReplyStatus::PluginFailed, "the exchange reports the fault its click raised");
	harness.expect(!IsWindow(window), "the panel window is gone");
	for (RequestKind kind : {RequestKind::List, RequestKind::Read, RequestKind::PanelClose})
		expectStatus(harness, request(harness, failed, kind, encodeEmptyPayload()),
			ReplyStatus::PluginFailed, "later requests answer PluginFailed as well");

	EditClient healthy = openPanelFixture(harness, host, panelBundle(harness, L"PanelAfterWindowFault.vst3"));
	openPanel(harness, healthy);
	harness.expectEqual(exchange(harness, healthy, 0, 0).frame, uint64_t{1}, "a new session gets its panel meanwhile");
	closeSession(harness, healthy);
	closeSession(harness, failed);
}
#endif
}
