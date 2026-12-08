/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The document tab bar as the main window builds it, and the check that a
	tab's close button stays inside its tab. Qt lays a tab's buttons out
	against the tab's outer rect, margins included, so a skin that leaves its
	gap between tabs on the right of each tab let the close button's hover
	square cover the tab's right border and part of the gap (Rack, reported
	2026-12-08).
*/

#pragma once

#include <QString>

class QTabWidget;
class QWidget;

namespace SkinGalleryDetail
{
// A DocumentTabWidget set up as MainWindow.ui sets it up (document mode,
// closable and movable tabs) holding three documents, the first current.
QTabWidget* buildDocumentTabsReplica(QWidget* parent);

// Hovers each tab's close button in turn and compares the tab bar with the
// button at rest. Every pixel that changes must lie inside the tab's rect
// and strictly inside the edges the tab paints there: over the span the
// hover changes, the outermost pixel seen from the right, the top and the
// bottom that differs from an empty tab bar of the same skin. A label that
// reached into the span would count as an edge too. A hover that changes
// nothing fails, since it leaves nothing to measure. Measures device pixels,
// so it holds at any scale. Prints one line per failing tab, starting with
// scope and name, and returns the number of failing tabs.
int checkTabCloseInsideTabs(QTabWidget* tabs, const char* scope, const QString& name);
}
