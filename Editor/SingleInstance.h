/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	One Editor per Windows session.

	Two Editors open on the same configuration each keep their own copy of
	the file and save it whole: with instant mode on, every edit in one
	window overwrote what the other had just written, and which version the
	audio service played depended on which window saved last. A second start
	now hands its file arguments to the running Editor, brings that window to
	the front and exits.

	The running Editor holds a named mutex (Local\, so each session has its
	own) and puts a property on its main window. A later start that finds
	the mutex taken looks for that window, sends the arguments with
	WM_COPYDATA, and the window opens them. The window may still be starting
	when the second start looks, so the second start waits for it a while.

	Not covered on purpose: an elevated Editor does not accept WM_COPYDATA
	from an unelevated start (Windows' message filter blocks it, and opening
	the filter would let any unelevated program make the elevated Editor open
	a configuration, which loads the plug-ins it names). That start only
	brings the elevated window forward. The headless checks and probes start
	their own Editors and never take part (main.cpp skips them).
*/

#pragma once

#include <optional>

#include <QString>
#include <QStringList>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "platform/windows/Win32Resource.h"

namespace SingleInstance
{
// The mutex every interactive Editor of a session claims.
inline constexpr wchar_t kMutexName[] = L"Local\\EqualizerAPO-XT.Editor";
// The property the running Editor puts on its main window.
inline constexpr wchar_t kWindowProperty[] = L"EqualizerAPO-XT.Editor.MainWindow";
// WM_COPYDATA's dwData for forwarded launch arguments.
inline constexpr ULONG_PTR kForwardedLaunch = 0x45415058;

// Claims name for this process for the guard's lifetime. first() is false
// when another process holds it, including one whose mutex this process may
// not open (an elevated Editor seen from an unelevated start). Any other
// failure counts as first: a broken mutex must never keep the Editor from
// starting.
class Guard
{
public:
	explicit Guard(const wchar_t* name);
	bool first() const;
	// Lets the next start be first while this process finishes shutting
	// down (plug-in teardown, update apply), when it has no window left to
	// take a launch.
	void release();

private:
	winutil::UniqueHandle mutex;
	bool owner = true;
};

// The launch arguments as WM_COPYDATA carries them: UTF-16, each argument
// followed by a NUL.
QByteArray encodeArguments(const QStringList& arguments);
// The arguments from a WM_COPYDATA payload; nothing when the message is not
// a forwarded launch or is malformed.
std::optional<QStringList> decodeArguments(const COPYDATASTRUCT* data);
// The files a forwarded launch asks to open: its arguments that are not
// options, as main() treats a first start's positional arguments.
QStringList launchFiles(const QStringList& arguments);

// Marks hwnd as the window a second start hands its launch to, and takes
// the mark off again (before the window is destroyed).
void markWindow(HWND hwnd, const wchar_t* property = kWindowProperty);
void unmarkWindow(HWND hwnd, const wchar_t* property = kWindowProperty);
// A top-level window carrying property, outside excludedProcess; nullptr
// when there is none.
HWND findWindow(const wchar_t* property, DWORD excludedProcess);
// Sends arguments to window as a forwarded launch. True when the window
// took them.
bool sendArguments(HWND window, const QStringList& arguments);
// What a second start does: waits up to timeoutMs for the running Editor's
// window, lets it come to the front and hands it the arguments. True when
// the window took them; when it could not (an elevated or busy Editor), the
// window is still brought forward.
bool forwardToRunningEditor(const QStringList& arguments, unsigned timeoutMs);
}
