/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The scene harness of the offscreen checks (audit #566 TD-38): what every
	check over the Editor's widgets does around its scenario. The checks keep
	their scenarios and their expectations; the harness owns letting the event
	loop settle, switching the skin under a check's rows, building a check's
	row scene or window scene, and counting a check's failures into its
	closing line.
*/

#pragma once

#include <memory>

#include <QByteArray>
#include <QList>
#include <QScrollArea>
#include <QSize>
#include <QString>
#include <QTemporaryDir>
#include <QtGlobal>

#include "Editor/FilterTable.h"

class AbstractAPOInfo;
class FilterCardRow;
class MainWindow;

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

// How long each phase of switchTableSkin took.
struct SkinSwitchTimes
{
	qint64 clearMs = 0;
	qint64 applyMs = 0;
	qint64 rebuildMs = 0;
};
// MainWindow::skinSelected's exact live sequence on a table that stays:
// tear the rows down BEFORE the global stylesheet swap (which also
// re-derives the palette), rebuild after, then wait for the queued plug-in
// loads and settle. The skin is noted for --list-mode (EditorGates).
SkinSwitchTimes switchTableSkin(FilterTable& table, const QString& skinId, bool dark);

// A row scene: a scroll area that starts at the check's size and hosts a
// fresh FilterTable built from configuration lines, hosted like MainWindow
// hosts it (GallerySupport.h). A check constructs it where it made its
// scroll area: the size, and whether the skin was applied before or after,
// decide the pixels.
class RowScene
{
public:
	explicit RowScene(const QSize& size = QSize(960, 720));
	RowScene(const RowScene&) = delete;
	RowScene& operator=(const RowScene&) = delete;

	// buildGateRows: the presentation --list-mode asked for.
	QList<FilterCardRow*> buildGateRows(const QString& configPath, const QList<QString>& lines,
		std::shared_ptr<AbstractAPOInfo> device = nullptr, unsigned long channelMask = 0);
	// buildRows: the gallery's presentation, cards unless the caller asks for rows.
	QList<FilterCardRow*> buildRows(const QString& configPath, const QList<QString>& lines,
		std::shared_ptr<AbstractAPOInfo> device = nullptr, unsigned long channelMask = 0,
		FilterTable::RenderMode mode = FilterTable::ModernCards);
	QScrollArea& scrollArea();
	// The table the last build put in the scroll area, or null.
	FilterTable* table() const;

private:
	QScrollArea area;
};

// A window scene: a temporary configuration folder and the MainWindow a
// check opens over it in the test mode, which reads no saved geometry, dock
// layout or open files. The folder outlives the windows, which a check opens
// one after another.
class WindowScene
{
public:
	WindowScene();
	~WindowScene();
	WindowScene(const WindowScene&) = delete;
	WindowScene& operator=(const WindowScene&) = delete;

	// False when the folder could not be made.
	bool isValid() const;
	QString filePath(const QString& name) const;
	// The window over the folder, constructed and nothing more.
	MainWindow& open();
	// The live-window probe mode: no saved geometry, dock layout or open
	// files are read, and the session writes no preferences. The window
	// loads path with instant mode set as asked and is shown and activated.
	MainWindow& openDocument(const QString& path, bool instantMode);
	// Destroys the window, then delivers the deferred deletes it left and
	// lets the events they cause run.
	void close();

private:
	QTemporaryDir folder;
	std::unique_ptr<MainWindow> window;
};

// A check's failures and its closing line. Every check ends with exactly one
// closing line on stderr,
//   "<Name>: PASS (0 failure(s))"  or  "<Name>: FAIL (<n> failure(s))",
// followed by "; <detail>" when the check has numbers of its own to give,
// and returns 0 for PASS and 1 for FAIL.
class GateVerdict
{
public:
	explicit GateVerdict(const char* name);
	GateVerdict(const GateVerdict&) = delete;
	GateVerdict& operator=(const GateVerdict&) = delete;

	// Counts a failure and prints "<Name>: <what>" when condition is false. Returns condition.
	bool expect(bool condition, const QString& what);
	void fail(const QString& what);
	// Failures a helper has already printed and counted (checkButtonNames and its like).
	void add(int failures);
	int failures() const;
	// Prints the closing line and returns the exit code.
	int finish(const QString& detail = QString());

private:
	QByteArray name;
	int count = 0;
};
}
