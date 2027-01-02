/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QStringList>

namespace PhoneShots
{
// The sample document of the phone pictures: each command of the catalogue
// once, with the catalogue's line (FilterCommandCatalog::sceneLine) or, for a
// command that names a file, a file that is not there, and a few special
// lines between them. Apart from PhoneShots.cpp, because EditorLogicTests
// compiles it: a command without a line here fails that suite.
QStringList representativeLines();
}
