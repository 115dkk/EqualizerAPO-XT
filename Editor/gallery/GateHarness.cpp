/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/gallery/GateHarness.h"

#include <QApplication>
#include <QElapsedTimer>

#include "Editor/widgets/cards/VSTPluginSession.h"

namespace SkinGalleryDetail
{
void settleEvents()
{
	QApplication::processEvents();
	// The live editor returns to the event loop between switches,
	// which is when deleteLater victims (combo popup containers,
	// editor internals) actually die; a bare processEvents() does
	// not deliver DeferredDelete, and without this the harness
	// accumulates a dead generation per switch that the real app
	// never keeps.
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	QApplication::processEvents();
}

bool settleLoads(int timeoutMs)
{
	settleEvents();
	const bool finished = VSTPluginSession::waitForPendingLoads(timeoutMs);
	settleEvents();
	return finished;
}

void settleFor(int milliseconds)
{
	QElapsedTimer clock;
	clock.start();
	while (clock.elapsed() < milliseconds)
		settleEvents();
}
}
