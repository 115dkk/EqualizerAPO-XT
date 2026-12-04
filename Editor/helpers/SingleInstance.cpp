/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SingleInstance.h"

namespace
{
// A launch carries a few paths; anything far larger is not one of ours.
constexpr DWORD kMaxPayloadBytes = 256 * 1024;
// How long a second start waits for the running Editor to answer.
constexpr UINT kSendTimeoutMs = 5000;

struct WindowSearch
{
	const wchar_t* property = nullptr;
	DWORD excludedProcess = 0;
	HWND found = nullptr;
};

BOOL CALLBACK matchWindow(HWND hwnd, LPARAM parameter)
{
	WindowSearch* search = reinterpret_cast<WindowSearch*>(parameter);
	if (GetPropW(hwnd, search->property) == nullptr)
		return TRUE;
	DWORD processId = 0;
	GetWindowThreadProcessId(hwnd, &processId);
	if (processId == search->excludedProcess)
		return TRUE;
	search->found = hwnd;
	return FALSE;
}
}

namespace SingleInstance
{

Guard::Guard(const wchar_t* name)
{
	SetLastError(ERROR_SUCCESS);
	mutex.reset(CreateMutexW(nullptr, FALSE, name));
	const DWORD error = GetLastError();
	if (!mutex)
	{
		// The mutex exists under a security descriptor this token may not
		// open: an elevated Editor holds it.
		owner = error != ERROR_ACCESS_DENIED;
		return;
	}
	if (error == ERROR_ALREADY_EXISTS)
	{
		owner = false;
		mutex.reset();
	}
}

bool Guard::first() const
{
	return owner;
}

void Guard::release()
{
	mutex.reset();
}

QByteArray encodeArguments(const QStringList& arguments)
{
	QByteArray payload;
	for (const QString& argument : arguments)
	{
		payload.append(reinterpret_cast<const char*>(argument.utf16()), argument.size() * qsizetype(sizeof(char16_t)));
		payload.append(2, '\0');
	}
	return payload;
}

std::optional<QStringList> decodeArguments(const COPYDATASTRUCT* data)
{
	if (data == nullptr || data->dwData != kForwardedLaunch || data->cbData > kMaxPayloadBytes
		|| data->cbData % sizeof(char16_t) != 0 || (data->cbData != 0 && data->lpData == nullptr))
		return std::nullopt;
	const QString text = QString::fromUtf16(static_cast<const char16_t*>(data->lpData),
		qsizetype(data->cbData / sizeof(char16_t)));
	if (!text.isEmpty() && !text.endsWith(QChar(u'\0')))
		return std::nullopt;
	QStringList arguments = text.split(QChar(u'\0'));
	// The terminator of the last argument leaves one empty entry behind.
	arguments.removeLast();
	return arguments;
}

QStringList launchFiles(const QStringList& arguments)
{
	QStringList files;
	for (const QString& argument : arguments)
	{
		if (!argument.isEmpty() && !argument.startsWith(QLatin1Char('-')))
			files.append(argument);
	}
	return files;
}

void markWindow(HWND hwnd, const wchar_t* property)
{
	if (hwnd != nullptr)
		SetPropW(hwnd, property, reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(1)));
}

void unmarkWindow(HWND hwnd, const wchar_t* property)
{
	if (hwnd != nullptr)
		RemovePropW(hwnd, property);
}

HWND findWindow(const wchar_t* property, DWORD excludedProcess)
{
	WindowSearch search{property, excludedProcess, nullptr};
	EnumWindows(matchWindow, reinterpret_cast<LPARAM>(&search));
	return search.found;
}

bool sendArguments(HWND window, const QStringList& arguments)
{
	const QByteArray payload = encodeArguments(arguments);
	COPYDATASTRUCT data = {};
	data.dwData = kForwardedLaunch;
	data.cbData = DWORD(payload.size());
	data.lpData = payload.isEmpty() ? nullptr : const_cast<char*>(payload.constData());
	DWORD_PTR answer = FALSE;
	if (SendMessageTimeoutW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data),
			SMTO_ABORTIFHUNG | SMTO_BLOCK, kSendTimeoutMs, &answer) == 0)
		return false;
	return answer == TRUE;
}

bool forwardToRunningEditor(const QStringList& arguments, unsigned timeoutMs)
{
	const ULONGLONG deadline = GetTickCount64() + timeoutMs;
	HWND window = findWindow(kWindowProperty, GetCurrentProcessId());
	while (window == nullptr && GetTickCount64() < deadline)
	{
		Sleep(100);
		window = findWindow(kWindowProperty, GetCurrentProcessId());
	}
	if (window == nullptr)
		return false;

	// This start is the foreground process (the user just launched it), so
	// it may pass the right to take the foreground on to the running Editor.
	DWORD processId = 0;
	GetWindowThreadProcessId(window, &processId);
	AllowSetForegroundWindow(processId);
	if (sendArguments(window, arguments))
		return true;
	// The Editor did not take the launch (elevated, or not answering): at
	// least show the user where it is.
	if (IsIconic(window))
		ShowWindowAsync(window, SW_RESTORE);
	SetForegroundWindow(window);
	return false;
}

}
