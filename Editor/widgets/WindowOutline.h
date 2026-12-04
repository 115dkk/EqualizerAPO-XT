/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QColor>

struct SkinTokens;
class QWidget;

// The one-pixel edge the custom frame draws around the main window where
// Windows 10 draws none (MainWindow::outlinesWindow). The window insets its
// contents by that pixel; the edge fills the margin. The skin gallery paints
// its window replica with the same calls (the windowedge scene).
namespace WindowOutline
{
// controlEdge while the window is active, the lighter borderStrong while
// another window is, as the native border steps back.
QColor color(const SkinTokens& tokens, bool active);
// Fills window's margin, the part of rect() outside contentsRect(), in the
// active skin's colour. Call from the window's paintEvent.
void paint(QWidget* window, bool active);
}
