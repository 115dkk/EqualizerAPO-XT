/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/gallery/GateHarness.h"

#include <cstdio>

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>

#include "Editor/EditorGates.h"
#include "Editor/FilterTable.h"
#include "Editor/MainWindow.h"
#include "Editor/SkinManager.h"
#include "Editor/gallery/GallerySupport.h"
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

RowScene::RowScene(const QSize& size)
{
	area.resize(size);
}

QList<FilterCardRow*> RowScene::buildGateRows(const QString& configPath, const QList<QString>& lines,
	std::shared_ptr<AbstractAPOInfo> device, unsigned long channelMask)
{
	return SkinGalleryDetail::buildGateRows(area, configPath, lines, device, channelMask);
}

QList<FilterCardRow*> RowScene::buildRows(const QString& configPath, const QList<QString>& lines,
	std::shared_ptr<AbstractAPOInfo> device, unsigned long channelMask, FilterTable::RenderMode mode)
{
	return SkinGalleryDetail::buildRows(area, configPath, lines, device, channelMask, mode);
}

QScrollArea& RowScene::scrollArea()
{
	return area;
}

FilterTable* RowScene::table() const
{
	return qobject_cast<FilterTable*>(area.widget());
}

WindowScene::WindowScene() = default;

WindowScene::~WindowScene() = default;

bool WindowScene::isValid() const
{
	return folder.isValid();
}

QString WindowScene::filePath(const QString& name) const
{
	return folder.filePath(name);
}

MainWindow& WindowScene::open()
{
	window = std::make_unique<MainWindow>(QDir(folder.path()), nullptr, nullptr, true);
	return *window;
}

MainWindow& WindowScene::openDocument(const QString& path, bool instantMode)
{
	MainWindow& opened = open();
	MainWindow::Probe probe = opened.probe();
	probe.suppressPreferenceWrites();
	probe.instantModeControl()->setChecked(instantMode);
	opened.load(path);
	opened.show();
	opened.activateWindow();
	return opened;
}

void WindowScene::close()
{
	window.reset();
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	QCoreApplication::processEvents();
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
