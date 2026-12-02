/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/gallery/GateHarness.h"

#include <cstdio>

#include <QApplication>
#include <QElapsedTimer>

#include "Editor/EditorGates.h"
#include "Editor/FilterTable.h"
#include "Editor/SkinManager.h"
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

SkinSwitchTimes switchTableSkin(FilterTable& table, const QString& skinId, bool dark)
{
	SkinSwitchTimes times;
	QElapsedTimer timer;
	timer.start();
	table.clearRows();
	times.clearMs = timer.restart();
	SkinManager::instance()->applySkin(skinId, dark);
	EditorGates::noteListModeSkin(skinId);
	times.applyMs = timer.restart();
	table.updateGuis();
	VSTPluginSession::waitForPendingLoads(30000);
	settleEvents();
	times.rebuildMs = timer.elapsed();
	return times;
}

GateVerdict::GateVerdict(const char* name)
	: name(name)
{
}

bool GateVerdict::expect(bool condition, const QString& what)
{
	if (!condition)
		fail(what);
	return condition;
}

void GateVerdict::fail(const QString& what)
{
	count++;
	std::fprintf(stderr, "%s: %s\n", name.constData(), what.toUtf8().constData());
	std::fflush(stderr);
}

void GateVerdict::add(int failures)
{
	count += failures;
}

int GateVerdict::failures() const
{
	return count;
}

int GateVerdict::finish(const QString& detail)
{
	std::fprintf(stderr, "%s: %s (%d failure(s))%s%s\n", name.constData(), count == 0 ? "PASS" : "FAIL", count,
		detail.isEmpty() ? "" : "; ", detail.toUtf8().constData());
	// A gate is a headless one-shot: when it finishes, every verdict has been
	// printed. Flush before returning its status to main, which now stops the
	// shared background workers before static destruction (audit #467 TD-33).
	std::fflush(nullptr);
	return count == 0 ? 0 : 1;
}
}
