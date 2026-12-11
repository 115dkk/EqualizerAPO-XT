/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Canned scenes for the mock-up and its shots. Nothing here measures: the
	numbers are made up, the same on every run.
*/

#pragma once

#include <QStringList>

#include "BenchModel.h"

namespace BenchFixtures
{
QStringList names();
BenchScene scene(const QString& name);
}
