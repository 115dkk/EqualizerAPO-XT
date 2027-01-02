/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/HostPanel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "asio/HostUiThread.h"
#include "runtime/lifetime/ScopeExit.h"
#include "vst/PluginCallGuard.h"
#include "vst/VSTPluginInstance.h"

namespace eapo::asio
{
namespace
{
	using vst::editwire::maxPanelCanvasHeight;
	using vst::editwire::maxPanelCanvasWidth;
	using vst::editwire::PanelExchangeReply;
	using vst::editwire::PanelInput;
	using vst::editwire::PanelSize;

	constexpr wchar_t panelClassName[] = L"EqualizerAPOHostPanel";
	constexpr UINT_PTR idleTimer = 1;
	constexpr UINT idleIntervalMs = 20;
	constexpr uint32_t opaque = 0xff000000u;
	constexpr uint32_t emptyPixel = opaque | 0x202020u;

	std::atomic<bool> panelClaimed{false};

	// Topmost first, as EnumWindows lists them.
	std::vector<HWND> threadTopLevelWindows()
	{
		std::vector<HWND> windows;
		EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
			if (GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId())
				reinterpret_cast<std::vector<HWND>*>(parameter)->push_back(window);
			return TRUE;
		}, reinterpret_cast<LPARAM>(&windows));
		return windows;
	}

	BOOL CALLBACK replaceProcedure(HWND window, LPARAM)
	{
		SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&DefWindowProcW));
		return TRUE;
	}

	// The system owns these windows of the thread, not the plug-in.
	bool belongsToInputMethod(HWND window)
	{
		wchar_t className[8] = {};
		return (GetClassLongPtrW(window, GCL_STYLE) & CS_IME) != 0
			|| (GetClassNameW(window, className, 8) != 0 && wcscmp(className, L"IME") == 0);
	}

	uint32_t blendPremultiplied(uint32_t source, uint32_t target) noexcept
	{
		const uint32_t uncovered = 255 - (source >> 24);
		uint32_t result = opaque;
		for (unsigned shift = 0; shift < 24; shift += 8)
		{
			const uint32_t under = (((target >> shift) & 0xff) * uncovered + 127) / 255;
			result |= (std::min)(255u, ((source >> shift) & 0xff) + under) << shift;
		}
		return result;
	}

	// The bounding rectangle of the pixels that differ, or an empty one.
	template<class CurrentRow>
	RECT changedBounds(const CurrentRow& current, const uint32_t* previous, int width, int height)
	{
		RECT bounds = {width, height, 0, 0};
		const size_t rowBytes = static_cast<size_t>(width) * sizeof(uint32_t);
		for (int y = 0; y < height; ++y)
		{
			const uint32_t* now = current(y);
			const uint32_t* before = previous + static_cast<size_t>(y) * width;
			if (std::memcmp(now, before, rowBytes) == 0)
				continue;
			bounds.top = (std::min)(bounds.top, static_cast<LONG>(y));
			bounds.bottom = y + 1;
			const int first = static_cast<int>(std::mismatch(now, now + width, before).first - now);
			int last = width - 1;
			while (now[last] == before[last])
				--last;
			bounds.left = (std::min)(bounds.left, static_cast<LONG>(first));
			bounds.right = (std::max)(bounds.right, static_cast<LONG>(last + 1));
		}
		return bounds.bottom == 0 ? RECT{} : bounds;
	}
}

HostPanel::Surface::~Surface()
{
	if (originalBitmap_ != nullptr)
		SelectObject(dc_.get(), originalBitmap_);
}

void HostPanel::Surface::ensure(int width, int height)
{
	if (width <= width_ && height <= height_)
		return;
	const int newWidth = (std::max)(width, width_);
	const int newHeight = (std::max)(height, height_);
	if (!dc_)
		dc_.reset(CreateCompatibleDC(nullptr));
	BITMAPINFO info = {};
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = newWidth;
	info.bmiHeader.biHeight = -newHeight;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void* pixels = nullptr;
	winutil::UniqueBitmap bitmap(dc_
		? CreateDIBSection(dc_.get(), &info, DIB_RGB_COLORS, &pixels, nullptr, 0) : nullptr);
	if (!bitmap)
		throw std::runtime_error("The panel bitmap could not be created.");
	const HGDIOBJ replaced = SelectObject(dc_.get(), bitmap.get());
	if (originalBitmap_ == nullptr)
		originalBitmap_ = replaced;
	bitmap_ = std::move(bitmap);
	pixels_ = static_cast<uint32_t*>(pixels);
	width_ = newWidth;
	height_ = newHeight;
}

HostPanel::HostPanel(PanelEnvironment& environment, VSTPluginInstance& instance, FaultSink faultSink)
	: environment_(environment), instance_(instance), faultSink_(std::move(faultSink))
{
}

HostPanel::~HostPanel()
{
	abandon();
}

HostPanel::Opening HostPanel::open(double scale, PanelSize& size)
{
	HostUiThread* uiThread = HostUiThread::current();
	if (uiThread == nullptr)
		return Opening::NoWindow;
	if (panelClaimed.exchange(true))
		return Opening::AnotherPanelOpen;
	holdsClaim_ = true;
	scale_ = scale;

	WNDCLASSW windowClass = {};
	windowClass.lpfnWndProc = &HostPanel::windowProc;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	windowClass.lpszClassName = panelClassName;
	RegisterClassW(&windowClass);
	const PanelEnvironment::Placement placement = environment_.placement();
	window_.reset(CreateWindowExW(WS_EX_TOOLWINDOW | placement.extendedStyle, panelClassName, L"",
		WS_POPUP | WS_CLIPCHILDREN, placement.x, placement.y,
		static_cast<int>(std::lround(400 * scale)), static_cast<int>(std::lround(300 * scale)),
		nullptr, nullptr, windowClass.hInstance, nullptr));
	if (!window_)
	{
		takeDown();
		return Opening::NoWindow;
	}
	SetWindowLongPtrW(window_.get(), GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
	uiThread->setFaultHandler([this](unsigned long code) { fail(L"a window message", code); });
	environment_.show(window_.get());

	short width = 0, height = 0;
	if (!instance_.startEditing(window_.get(), &width, &height, scale))
	{
		takeDown();
		return Opening::NoEditor;
	}
	if (!setEditorSize(width, height))
	{
		close();
		return Opening::TooLarge;
	}
	instance_.setSizeWindowFunc([this](int newWidth, int newHeight) { setEditorSize(newWidth, newHeight); });
	instance_.setAutomateFunc([edits = edits_] { edits->fetch_add(1, std::memory_order_relaxed); });
	SetTimer(window_.get(), idleTimer, idleIntervalMs, nullptr);

	RECT client = {};
	GetClientRect(window_.get(), &client);
	size.width = static_cast<uint32_t>(client.right);
	size.height = static_cast<uint32_t>(client.bottom);
	if (!validPanelSize(size))
	{
		close();
		return Opening::NoWindow;
	}
	return Opening::Opened;
}

// startEditing and the resize callback report logical pixels rounded from the
// physical ones, so scaling back can miss by a pixel. The editor's own window
// still has the exact size.
SIZE HostPanel::physicalSize(int logicalWidth, int logicalHeight) const noexcept
{
	const auto logical = [this](LONG physical) { return static_cast<int>(physical / scale_ + 0.5); };
	for (HWND child = GetWindow(window_.get(), GW_CHILD); child != nullptr; child = GetWindow(child, GW_HWNDNEXT))
	{
		RECT rect = {};
		GetWindowRect(child, &rect);
		const SIZE exact = {rect.right - rect.left, rect.bottom - rect.top};
		if (logical(exact.cx) == logicalWidth && logical(exact.cy) == logicalHeight)
			return exact;
	}
	return {std::lround(logicalWidth * scale_), std::lround(logicalHeight * scale_)};
}

bool HostPanel::setEditorSize(int logicalWidth, int logicalHeight)
{
	const SIZE size = physicalSize(logicalWidth, logicalHeight);
	if (!vst::editwire::validPanelSize({static_cast<uint32_t>(size.cx), static_cast<uint32_t>(size.cy)}))
		return false;
	SetWindowPos(window_.get(), nullptr, 0, 0, size.cx, size.cy,
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	return true;
}

void HostPanel::deliver(std::span<const PanelInput> inputs)
{
	POINT origin = {};
	ClientToScreen(window_.get(), &origin);
	for (const PanelInput& input : inputs)
	{
		// Far enough for any drag, and the sums stay within a LONG.
		const POINT screen = {origin.x + std::clamp<LONG>(input.x, -32768, 32767),
			origin.y + std::clamp<LONG>(input.y, -32768, 32767)};
		environment_.deliver(window_.get(), input, screen);
	}
}

bool HostPanel::workPending() noexcept
{
	return HIWORD(GetQueueStatus(QS_INPUT | QS_ALLPOSTMESSAGE | QS_PAINT)) != 0;
}

void HostPanel::drawWindow(HWND window, const RECT& source, POINT target)
{
	const int width = source.right - source.left;
	const int height = source.bottom - source.top;
	// Without DCX_USESTYLE the child windows of a WS_CLIPCHILDREN window stay
	// part of the source.
	const HDC windowDc = GetDCEx(window, nullptr, DCX_CACHE | DCX_WINDOW);
	if (windowDc == nullptr)
		return;
	SCOPE_EXIT { ReleaseDC(window, windowDc); };
	// The panel itself is opaque whatever style its environment gives it.
	if (window == window_.get() || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_LAYERED) == 0)
	{
		BitBlt(canvas_.dc(), target.x, target.y, width, height, windowDc, source.left, source.top, SRCCOPY);
		return;
	}

	layer_.ensure(width, height);
	BitBlt(layer_.dc(), 0, 0, width, height, windowDc, source.left, source.top, SRCCOPY);
	GdiFlush();
	bool hasAlpha = false;
	for (int y = 0; y < height && !hasAlpha; ++y)
		hasAlpha = std::any_of(layer_.row(y), layer_.row(y) + width, [](uint32_t pixel) { return (pixel >> 24) != 0; });
	for (int y = 0; y < height; ++y)
	{
		const uint32_t* from = layer_.row(y);
		uint32_t* to = canvas_.row(target.y + y) + target.x;
		if (hasAlpha)
			std::transform(from, from + width, to, to, blendPremultiplied);
		else
			std::copy_n(from, width, to);
	}
}

void HostPanel::capture(uint64_t knownFrame, PanelExchangeReply& reply)
{
	reply = {};
	reply.edits = edits_->load(std::memory_order_relaxed);

	struct Part
	{
		HWND window;
		RECT rect;
	};
	POINT origin = {};
	ClientToScreen(window_.get(), &origin);
	RECT client = {};
	GetClientRect(window_.get(), &client);
	std::vector<Part> parts;
	LONG right = (std::max)(1L, client.right);
	LONG bottom = (std::max)(1L, client.bottom);
	// A plug-in's menus and combo box lists are top-level windows of their own.
	for (HWND window : threadTopLevelWindows())
	{
		RECT rect = {};
		if (window == window_.get() || !IsWindowVisible(window) || IsIconic(window)
			|| !GetWindowRect(window, &rect))
			continue;
		OffsetRect(&rect, -origin.x, -origin.y);
		if (rect.right <= 0 || rect.bottom <= 0 || IsRectEmpty(&rect))
			continue;
		right = (std::max)(right, rect.right);
		bottom = (std::max)(bottom, rect.bottom);
		parts.push_back({window, rect});
	}
	parts.push_back({window_.get(), client});
	const int width = (std::min)(right, static_cast<LONG>(maxPanelCanvasWidth));
	const int height = (std::min)(bottom, static_cast<LONG>(maxPanelCanvasHeight));

	canvas_.ensure(width, height);
	GdiFlush();
	for (int y = 0; y < height; ++y)
		std::fill_n(canvas_.row(y), width, emptyPixel);
	const RECT bounds = {0, 0, width, height};
	// The panel is at the bottom; the list is topmost first.
	for (auto part = parts.rbegin(); part != parts.rend(); ++part)
	{
		RECT visible = {};
		if (!IntersectRect(&visible, &part->rect, &bounds))
			continue;
		const POINT target = {visible.left, visible.top};
		OffsetRect(&visible, -part->rect.left, -part->rect.top);
		drawWindow(part->window, visible, target);
	}
	GdiFlush();
	for (int y = 0; y < height; ++y)
	{
		uint32_t* row = canvas_.row(y);
		std::transform(row, row + width, row, [](uint32_t pixel) { return pixel | opaque; });
	}

	const bool whole = sentFrame_ == 0 || knownFrame != sentFrame_ || width != sentWidth_ || height != sentHeight_;
	const RECT dirty = whole ? bounds
		: changedBounds([this](int y) { return canvas_.row(y); }, sent_.data(), width, height);
	reply.width = static_cast<uint32_t>(width);
	reply.height = static_cast<uint32_t>(height);
	reply.frame = sentFrame_;
	if (IsRectEmpty(&dirty))
		return;

	const size_t dirtyWidth = static_cast<size_t>(dirty.right - dirty.left);
	const size_t rowBytes = dirtyWidth * sizeof(uint32_t);
	reply.pixels.resize(rowBytes * (dirty.bottom - dirty.top));
	sent_.resize(static_cast<size_t>(width) * height);
	uint8_t* target = reply.pixels.data();
	for (LONG y = dirty.top; y < dirty.bottom; ++y, target += rowBytes)
	{
		const uint32_t* source = canvas_.row(y) + dirty.left;
		// A little-endian 0xffRRGGBB is B,G,R,255 in memory.
		std::memcpy(target, source, rowBytes);
		std::memcpy(sent_.data() + static_cast<size_t>(y) * width + dirty.left, source, rowBytes);
	}
	sentWidth_ = width;
	sentHeight_ = height;
	reply.frame = ++sentFrame_;
	reply.left = dirty.left;
	reply.top = dirty.top;
	reply.dirtyWidth = static_cast<uint32_t>(dirtyWidth);
	reply.dirtyHeight = static_cast<uint32_t>(dirty.bottom - dirty.top);
}

void HostPanel::close()
{
	if (!window_)
		return;
	instance_.stopEditing();
	takeDown();
}

void HostPanel::takeDown() noexcept
{
	if (window_)
	{
		detachFromPlugin();
		window_.reset();
	}
	if (std::exchange(holdsClaim_, false))
		panelClaimed.store(false);
}

void HostPanel::detachFromPlugin() noexcept
{
	instance_.setSizeWindowFunc(nullptr);
	instance_.setAutomateFunc(nullptr);
	if (HostUiThread* uiThread = HostUiThread::current())
		uiThread->setFaultHandler(nullptr);
	KillTimer(window_.get(), idleTimer);
	SetWindowLongPtrW(window_.get(), GWLP_USERDATA, 0);
}

void HostPanel::abandon() noexcept
{
	// The session behind it may end while the plug-in is still inside the idle
	// call.
	faultSink_ = nullptr;
	if (window_)
	{
		// Destroying a window sends messages to its procedure. Everything the
		// editor showed gets the system's procedure first, and with it the
		// timers and paint messages of these windows no longer reach the plug-in.
		for (HWND window : threadTopLevelWindows())
		{
			if (window == window_.get() || belongsToInputMethod(window)
				|| (!IsWindowVisible(window) && GetAncestor(window, GA_ROOTOWNER) != window_.get()))
				continue;
			replaceProcedure(window, 0);
			EnumChildWindows(window, &replaceProcedure, 0);
			DestroyWindow(window);
		}
		EnumChildWindows(window_.get(), &replaceProcedure, 0);
	}
	takeDown();
}

void HostPanel::endModalLoops() noexcept
{
	EndMenu();
	if (const HWND capture = GetCapture())
		PostMessageW(capture, WM_CANCELMODE, 0, 0);
	for (HWND window : threadTopLevelWindows())
	{
		wchar_t className[8] = {};
		// The class of message boxes and other dialogs.
		if (IsWindowVisible(window) && GetClassNameW(window, className, 8) != 0
			&& wcscmp(className, L"#32770") == 0)
			PostMessageW(window, WM_CLOSE, 0, 0);
	}
}

void HostPanel::fail(const wchar_t* step, unsigned long code)
{
	const FaultSink sink = std::exchange(faultSink_, nullptr);
	abandon();
	if (sink)
		sink(step, code);
}

void HostPanel::idle()
{
	// The idle call can enter a message loop, which delivers this timer again.
	if (idling_)
		return;
	idling_ = true;
	const PluginCallResult result = pluginCallGuarded([this] { instance_.doIdle(); });
	idling_ = false;
	if (!result)
		fail(L"doIdle", result.exceptionCode);
}

LRESULT CALLBACK HostPanel::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	HostPanel* panel = reinterpret_cast<HostPanel*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	switch (message)
	{
	case WM_TIMER:
		if (panel != nullptr && wParam == idleTimer)
		{
			panel->idle();
			return 0;
		}
		break;
	case WM_ERASEBKGND:
	{
		const HDC dc = reinterpret_cast<HDC>(wParam);
		RECT client = {};
		GetClientRect(window, &client);
		SetDCBrushColor(dc, emptyPixel & 0xffffff);
		FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
		return 1;
	}
	case WM_CLOSE:
		// Only the session takes the panel down.
		return 0;
	default:
		break;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}
}
