/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

// The whole screen on its side for one view, as a game takes it: the window
// turns to landscape whichever way the phone is held, and the system bars go
// away until a swipe from the edge.
namespace PhoneScreen
{
// GUI thread. Asking again changes nothing.
void holdLandscape();
// Gives back the orientation the window had asked for before, and the bars.
void releaseLandscape();
bool landscapeHeld();
}
