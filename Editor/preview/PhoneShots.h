/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QStringList>

namespace PhoneShots
{
// --phone-shots <outDir> [--shot-size <W>x<H>] [--shot-skins id,id,...]
// [--shot-config <file>] [--shot-language <code>] [--shot-shell phone|desktop]
// Returns 0 when every picture was written, 1 when one failed, 2 on bad usage.
int run(const QStringList& arguments);
}
