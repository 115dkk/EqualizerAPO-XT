/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The rows of the skin gallery, which the close/save sweep and the other
	offscreen gates build too. Apart from GallerySupport, because
	EditorLogicTests compiles it: a command of the catalogue without a row
	here fails that suite.
*/

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace SkinGalleryDetail
{
struct GalleryRow
{
	QString name;
	QString line;
	// The command this row stands for: one row per command, with the
	// catalogue's line (FilterCommandCatalog::sceneLine) or, for a command
	// that names a file, a line over the gallery's fixture. Empty for a scene
	// of something special, such as an extreme value or a refused line.
	QString command;
};

QList<GalleryRow> listedGalleryRows();

// The built-in #246 profile as the codec writes it, which the Subwoofer
// Routing rows and their linked-profile fixture hold; empty on failure.
QByteArray subwooferRoutingPresetJson();
}
