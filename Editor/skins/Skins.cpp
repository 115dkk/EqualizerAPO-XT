/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Skins.h"
#include "shared/SkinSupport.h"
#include "SkinThemeData.h"
#include "services/app/SkinIds.h"

namespace Skins
{
constexpr ISkin* (*implementations[])() = {studioSkin, minimalSkin, flatSkin, rackSkin, matrixSkin};
static_assert(SkinIds::complete(implementations));

QList<ISkin*> all()
{
	QList<ISkin*> result;
	for (auto implementation : implementations)
		result.append(implementation());
	return result;
}

ISkin* byId(const QString& id)
{
	// Alias resolution and the studio fallback live in SkinThemeData so
	// satellite tools resolve stored ids exactly like the Editor.
	return implementations[SkinThemeData::indexOf(id)]();
}
}
