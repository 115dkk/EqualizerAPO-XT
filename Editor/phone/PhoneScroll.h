/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

class QScrollerProperties;
class QWidget;

// How a finger scrolls the phone shell's lists and sheets (docs/PhoneLayout.md,
// "Scrolling with a finger"). Every scrolling viewport of the shell goes
// through enable(), so they all start a drag at the same distance, fling at the
// same speed, and never press or click what a scrolling finger started on.
namespace PhoneScroll
{
// Qt's defaults (QScrollerProperties) next to Android's (ViewConfiguration),
// and what the shell uses. Qt waits for 5 mm of travel before a drag scrolls
// and flings at 0.5 m/s at most; Android's touch slop is 8 dp (about 1.3 mm)
// and its fastest fling 8000 dp/s (about 1.27 m/s). The shell sits between
// the two. A press reaches the control under the finger only after the finger
// has stayed put for PressDelaySeconds or lifted, so a drag that starts within
// that time scrolls and the control sees nothing; Qt's default is 0.25 s.
constexpr double DragStartMeters = 0.0025;
constexpr double MaximumVelocityMetersPerSecond = 0.8;
constexpr double PressDelaySeconds = 0.2;
// A tap on a list that still moves faster than this stops it and clicks
// nothing. Qt's default is 0.0665 m/s; Android stops every fling on touch.
constexpr double ClickThroughMetersPerSecond = 0.02;
// The sideways range, in pixels, a list that scrolls only up and down reports
// to the scroller, so that a drag whose first stretch goes sideways still
// scrolls it. Less than half a pixel, so the list never moves sideways; the
// scroller does not overshoot sideways either (properties()).
constexpr double SidewaysRange = 0.25;

// The properties above on top of Qt's defaults.
QScrollerProperties properties();

// Makes viewport (a scroll area's or an item view's) pan under a finger with
// properties(). Qt's mouse-button gesture is used on purpose: Qt turns an
// unhandled touch into mouse events, and only that gesture holds the press
// back until the finger rests or lifts, and cancels a press already sent once
// the drag starts. The touch gesture does neither, so a button that scrolled
// along under the finger was clicked when the finger lifted. A drag may also
// start on a slider or a knob, which Qt's scroll areas otherwise refuse, a
// list that scrolls only up and down still scrolls when the drag starts a
// little sideways, and a touch that Qt would turn into a double-click stays a
// press unless it is a second tap on the spot of a first. Callers ask
// PhoneLayout::active() first.
void enable(QWidget* viewport);

// A control that turns or moves with a drag (a knob, a point on a graph)
// calls this when it takes a press. The scroller around it keeps still until
// the finger lifts, so the drag turns the control instead of scrolling the
// list away from under it. Without the phone shell, or outside a scrolling
// viewport, it does nothing.
void claim(QWidget* control);
}
