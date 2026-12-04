/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

// One Editor per session (Editor/helpers/SingleInstance.h): the mutex a
// running Editor holds, the WM_COPYDATA payload a second start sends, and
// the hand-over to a marked window, here against a hidden window of this
// process instead of a second Editor.

#include "EditorLogicTestSupport.h"

#include "Editor/helpers/SingleInstance.h"

#include <QByteArray>
#include <optional>
#include <string>

namespace
{
// A name no real Editor and no other test run uses.
std::wstring uniqueName(const wchar_t* purpose)
{
	return std::wstring(L"EqualizerAPO-XT.EditorLogicTests.") + purpose + L"."
		+ std::to_wstring(GetCurrentProcessId());
}

std::optional<QStringList> decodePayload(const QByteArray& payload,
	ULONG_PTR kind = SingleInstance::kForwardedLaunch)
{
	COPYDATASTRUCT data = {};
	data.dwData = kind;
	data.cbData = DWORD(payload.size());
	data.lpData = payload.isEmpty() ? nullptr : const_cast<char*>(payload.constData());
	return SingleInstance::decodeArguments(&data);
}

// What the test window last took from a forwarded launch.
QStringList* receivedLaunch = nullptr;

LRESULT CALLBACK launchWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_COPYDATA && receivedLaunch != nullptr)
	{
		const std::optional<QStringList> arguments =
			SingleInstance::decodeArguments(reinterpret_cast<const COPYDATASTRUCT*>(lParam));
		if (!arguments)
			return FALSE;
		*receivedLaunch = *arguments;
		return TRUE;
	}
	return DefWindowProcW(hwnd, message, wParam, lParam);
}
}

TEST_CASE(EditorLogicTests, testSingleInstanceGuardLetsOneHolderClaimTheName)
{
	const std::wstring name = L"Local\\" + uniqueName(L"Guard");
	SingleInstance::Guard running(name.c_str());
	expectTrue(running.first(), "the first claim of a free name owns it");
	{
		SingleInstance::Guard second(name.c_str());
		expectFalse(second.first(), "a second claim while the first holds the name does not own it");
	}
	running.release();
	SingleInstance::Guard next(name.c_str());
	expectTrue(next.first(), "after the holder lets go, the next claim owns the name");
}

TEST_CASE(EditorLogicTests, testForwardedLaunchArgumentsSurviveTheMessage)
{
	const QString koreanPath = QString::fromUtf16(
		u"C:\\Users\\\uC0AC\uC6A9\uC790\\Downloads\\22 \uB300\uD615\uCC44\uB110.txt");
	const QStringList arguments = {QStringLiteral("--restart"), QString(), koreanPath};
	const std::optional<QStringList> decoded = decodePayload(SingleInstance::encodeArguments(arguments));
	requireTrue(decoded.has_value(), "a forwarded launch decodes");
	expectEqual(*decoded, arguments, "options, an empty argument and a Korean path come back as sent");

	const std::optional<QStringList> none = decodePayload(SingleInstance::encodeArguments({}));
	requireTrue(none.has_value(), "a launch without arguments decodes");
	expectTrue(none->isEmpty(), "a launch without arguments carries none");

	const QByteArray payload = SingleInstance::encodeArguments({QStringLiteral("room.txt")});
	expectFalse(decodePayload(payload, 1).has_value(), "another program's WM_COPYDATA is not a launch");
	expectFalse(decodePayload(payload + QByteArray(1, 'x')).has_value(), "an odd byte count is refused");
	expectFalse(decodePayload(payload.chopped(2)).has_value(), "an argument without its terminator is refused");
	expectFalse(SingleInstance::decodeArguments(nullptr).has_value(), "no payload at all is refused");

	COPYDATASTRUCT missing = {};
	missing.dwData = SingleInstance::kForwardedLaunch;
	missing.cbData = 4;
	expectFalse(SingleInstance::decodeArguments(&missing).has_value(), "a size with no data behind it is refused");

	const QByteArray oversized(256 * 1024 + 2, '\0');
	expectFalse(decodePayload(oversized).has_value(), "a payload larger than any launch is refused");
}

TEST_CASE(EditorLogicTests, testForwardedLaunchOpensOnlyItsFiles)
{
	const QStringList arguments = {QStringLiteral("--restart"), QString(), QStringLiteral("room.txt"),
		QStringLiteral("C:\\EQ\\config.txt")};
	expectEqual(SingleInstance::launchFiles(arguments),
		QStringList({QStringLiteral("room.txt"), QStringLiteral("C:\\EQ\\config.txt")}),
		"options and empty arguments are not files to open");
}

TEST_CASE(EditorLogicTests, testForwardedLaunchReachesTheMarkedWindow)
{
	const std::wstring className = uniqueName(L"LaunchWindow");
	const std::wstring property = uniqueName(L"Property");
	HINSTANCE instance = GetModuleHandleW(nullptr);
	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.lpfnWndProc = launchWindowProc;
	windowClass.hInstance = instance;
	windowClass.lpszClassName = className.c_str();
	requireTrue(RegisterClassExW(&windowClass) != 0, "the test window class registers");
	// Hidden, but top-level: EnumWindows, which the second start searches
	// with, does not list message-only windows.
	HWND window = CreateWindowExW(0, className.c_str(), L"", WS_OVERLAPPED, 0, 0, 10, 10,
		nullptr, nullptr, instance, nullptr);
	requireTrue(window != nullptr, "the test window exists");

	expectTrue(SingleInstance::findWindow(property.c_str(), 0) == nullptr,
		"an unmarked window is not a running Editor");
	SingleInstance::markWindow(window, property.c_str());
	expectTrue(SingleInstance::findWindow(property.c_str(), 0) == window,
		"the marked window is found");
	expectTrue(SingleInstance::findWindow(property.c_str(), GetCurrentProcessId()) == nullptr,
		"a start never finds its own process's window");

	QStringList received;
	receivedLaunch = &received;
	const QStringList arguments = {QStringLiteral("room.txt"), QStringLiteral("--restart")};
	expectTrue(SingleInstance::sendArguments(window, arguments), "the window takes the launch");
	expectEqual(received, arguments, "the window receives the arguments as sent");
	receivedLaunch = nullptr;
	expectFalse(SingleInstance::sendArguments(window, arguments),
		"a window that does not answer TRUE has not taken the launch");

	SingleInstance::unmarkWindow(window, property.c_str());
	expectTrue(SingleInstance::findWindow(property.c_str(), 0) == nullptr,
		"a window whose mark came off is no longer found");
	DestroyWindow(window);
	UnregisterClassW(className.c_str(), instance);
}
