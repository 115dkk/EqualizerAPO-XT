/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EqualizerAPOHost/WinePanelEnvironment.h"

#include "asio/VBlankWait.h"
#include "platform/windows/ComPtr.h"
#include "services/logging/Logging.h"

#include <dxgi.h>

using eapo::vst::editwire::PanelInput;
using eapo::vst::editwire::PanelInputType;

namespace
{
	void sendMouse(DWORD flags, DWORD data = 0)
	{
		INPUT input = {};
		input.type = INPUT_MOUSE;
		input.mi.dwFlags = flags;
		input.mi.mouseData = data;
		SendInput(1, &input, sizeof(input));
	}

	void sendKey(WORD virtualKey, WORD scan, DWORD flags)
	{
		INPUT input = {};
		input.type = INPUT_KEYBOARD;
		input.ki.wVk = virtualKey;
		input.ki.wScan = scan;
		input.ki.dwFlags = flags;
		SendInput(1, &input, sizeof(input));
	}

	// Keys that share a scan code with the numeric keypad.
	DWORD extendedFlag(WORD virtualKey)
	{
		switch (virtualKey)
		{
		case VK_PRIOR: case VK_NEXT: case VK_END: case VK_HOME:
		case VK_LEFT: case VK_UP: case VK_RIGHT: case VK_DOWN:
		case VK_INSERT: case VK_DELETE: case VK_DIVIDE: case VK_NUMLOCK:
		case VK_RCONTROL: case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_APPS:
			return KEYEVENTF_EXTENDEDKEY;
		default:
			return 0;
		}
	}
}

void prepareWineDisplay() noexcept
{
	// Loaded by name, so the host has no dxgi import on Windows, and never
	// freed: ensureVBlankWait can leave a changed vtable in it.
	const HMODULE module = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
	const auto createFactory = module != nullptr
		? reinterpret_cast<CreateFactory>(GetProcAddress(module, "CreateDXGIFactory")) : nullptr;
	winutil::ComPtr<IDXGIFactory> factory;
	winutil::ComPtr<IDXGIAdapter> adapter;
	winutil::ComPtr<IDXGIOutput> output;
	if (createFactory == nullptr
		|| FAILED(createFactory(__uuidof(IDXGIFactory), reinterpret_cast<void**>(factory.put()))) || !factory
		|| FAILED(factory->EnumAdapters(0, adapter.put())) || !adapter
		|| FAILED(adapter->EnumOutputs(0, output.put())) || !output)
	{
		LogFStatic(L"Engine host: no display output to check, so some plug-in editors may not repaint");
		return;
	}
	switch (eapo::asio::ensureVBlankWait(*output.get()))
	{
	case eapo::asio::VBlankWait::Works:
		break;
	case eapo::asio::VBlankWait::Replaced:
		LogFStatic(L"Engine host: WaitForVBlank is missing and was replaced with a timed wait");
		break;
	case eapo::asio::VBlankWait::NotReplaced:
		LogFStatic(L"Engine host: WaitForVBlank is missing and could not be replaced, so some plug-in editors may not repaint");
		break;
	}
}

void WinePanelEnvironment::show(HWND panel)
{
	ShowWindow(panel, SW_SHOW);
	SetForegroundWindow(panel);
	SetFocus(panel);
}

void WinePanelEnvironment::deliver(HWND, const PanelInput& input, POINT screen)
{
	const bool right = input.value == 1;
	const WORD key = static_cast<WORD>(input.value);
	switch (input.type)
	{
	case PanelInputType::PointerMove:
		SetCursorPos(screen.x, screen.y);
		sendMouse(MOUSEEVENTF_MOVE);
		break;
	case PanelInputType::PointerDown:
		SetCursorPos(screen.x, screen.y);
		sendMouse(right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN);
		break;
	case PanelInputType::PointerUp:
		SetCursorPos(screen.x, screen.y);
		sendMouse(right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP);
		break;
	case PanelInputType::Wheel:
		SetCursorPos(screen.x, screen.y);
		sendMouse(MOUSEEVENTF_WHEEL, static_cast<DWORD>(input.value));
		break;
	case PanelInputType::KeyDown:
	case PanelInputType::KeyUp:
		sendKey(key, static_cast<WORD>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC)),
			extendedFlag(key) | (input.type == PanelInputType::KeyUp ? KEYEVENTF_KEYUP : 0));
		break;
	case PanelInputType::Text:
		sendKey(0, key, KEYEVENTF_UNICODE);
		sendKey(0, key, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
		break;
	}
}
