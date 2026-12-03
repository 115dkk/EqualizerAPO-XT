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
// The 44 px floor of a field under the Heritage presentation (PhoneStyle);
// an editor's button pinned lower than this counts as pinned (FilterCardRow).
constexpr int FieldHeight = 44;
// A card body's margin above its first control and below its last.
constexpr int CardBodyMargin = 6;
constexpr int GraphBarHeight = 48;
// Below this width the list never uses the one-line rows.
constexpr int RowsMinimumWidth = 600;

// True when widget's window is narrower than RowsMinimumWidth (the window's
// own width once it has one, else the primary screen's). Callers ask
// active() first.
bool narrow(const QWidget* widget);

// The height of the system bars over the bottom edge of widget's window
// (Android's navigation bar), which a sheet's content keeps clear of. The
// host preview can set one to stand in for the bars it does not have.
int bottomInset(const QWidget* widget);
void setPreviewBottomInset(int inset);
}
