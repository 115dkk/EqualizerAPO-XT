/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

class FilterPickerView;
class QWidget;

// The filter picker in the phone's sheet (FilterTable::chooseFilterTemplate).
namespace PhonePicker
{
// Readies a skin's picker for a finger: rows a finger can hit, a search
// field that waits for a tap, and the shell's finger scroller on every list
// (docs/PhoneLayout.md, 'Scrolling with a finger'). A picker with no list of
// its own (the Matrix board) goes into a scroll area. Returns the widget the
// sheet shows: the picker, or that scroll area.
QWidget* prepare(FilterPickerView* view);
}
