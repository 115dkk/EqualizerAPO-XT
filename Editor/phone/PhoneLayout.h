/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

class QWidget;

// The single test for the phone shell (docs/PhoneLayout.md). Every place
// that lays the window out differently on a phone asks active(); nothing
// branches on the platform or the window size on its own.
namespace PhoneLayout
{
// True when the Editor is built for Android, or when the host preview
// (PhoneShots) asked for the phone shell before it built the window.
bool active();
// The host preview's switch. It must be set before the skin is applied and
// before the window is built; turning it on or off for a live window is not
// supported.
void setPreviewActive(bool active);

// Metrics in logical pixels, shared by the shell's parts.
constexpr int AppBarHeight = 56;
constexpr int TouchTarget = 48;
constexpr int SheetRowHeight = 52;
// The 44 px floor a phone field had; the control height is derived from it
// (PhoneStyle::controlHeight).
constexpr int FieldHeight = 44;
constexpr int GraphBarHeight = 48;
// Below this width the list never uses the one-line rows.
constexpr int RowsMinimumWidth = 600;

// True when widget's window is narrower than RowsMinimumWidth (the window's
// own width once it has one, else the primary screen's). Callers ask
// active() first.
bool narrow(const QWidget* widget);
}
