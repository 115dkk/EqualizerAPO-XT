/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

class QApplication;

/*
	Point sizes resolved at 96 DPI on a platform whose logical DPI is not 96.
	Qt for Android reports a logical DPI of 72, and a widget resolves point
	sizes against its screen's logical DPI (QWidget::metric), so every point
	size in the skins' sheets and code came out at three quarters of the size
	the Windows Editor and the host gallery draw. Qt::AA_Use96Dpi does not
	reach widgets: it covers fonts with no paint device, pixmaps and images.
*/
namespace PointSizeDpi
{
// Installs one application event filter that gives every top-level widget a
// DPI of 96 for its fonts, which its children inherit. Call it right after
// the QApplication exists, before any widget is created, and only where the
// screen's logical DPI is not 96.
void install(QApplication& application);
}
