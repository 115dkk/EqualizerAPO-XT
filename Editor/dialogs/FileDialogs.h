/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2016  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <QString>

class QFileDialog;

namespace FileDialogs
{
// Shared setup for every file dialog the Editor opens. Under a skin the
// dialog switches to Qt's widget-based (non-native) implementation so the
// app-wide skin sheet reaches it, gets a sidebar seeded with the config
// root and the user's standard folders, and is dressed by the active
// skin (SkinManager::styleFileDialog). In heritage mode this is a no-op:
// the platform-native dialog is part of the unmodernized original. It is
// also a no-op when the user chose the Windows dialog
// (useNativeFileDialog). Call it right after constructing the dialog,
// before exec().
void prepareFileDialog(QFileDialog& dialog);
// A VST3 bundle is a directory named *.vst3, which a file-mode dialog can
// only enter, never pick. This makes entering the bundle count as picking
// it. directoryEntered needs the widget-based dialog, so the native
// dialog is opted out even where prepareFileDialog kept it (heritage
// skin, legacy rows) - working selection beats frozen chrome there.
// The one exception is the user's own choice of the Windows dialog
// (useNativeFileDialog): there the user picks the binary inside the
// bundle and vst3BundleForInnerBinary maps it back.
void enableVst3BundleSelection(QFileDialog& dialog);
// The Windows dialog cannot pick a bundle directory, only the module
// inside it. <X>.vst3/Contents/<platform>/<name>.vst3 with <X>.vst3 a
// directory is returned as <X>.vst3; any other path comes back unchanged.
QString vst3BundleForInnerBinary(const QString& path);
}
