/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The scene harness of the offscreen checks (audit #566 TD-38): what every
	check over the Editor's widgets does around its scenario. The checks keep
	their scenarios and their expectations; the harness owns letting the event
	loop settle.
*/

#pragma once

namespace SkinGalleryDetail
{
// Lets the event loop finish what a step started: posted events, deferred
// deletes, then the events those caused.
void settleEvents();
// settleEvents, then the queued plug-in loads (VSTPluginSession::waitForPendingLoads),
// then settleEvents again. False when the loads did not finish in time.
bool settleLoads(int timeoutMs = 30000);
// settleEvents repeated until this much time has passed, for timers a step armed.
void settleFor(int milliseconds);
}
