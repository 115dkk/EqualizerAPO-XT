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
QList<ISkin*> all()
{
#define SKIN(name, sheet) name##Skin(),
	return { EAPO_SKIN_IDS(SKIN) };
#undef SKIN
}

ISkin* byId(const QString& id)
{
	// Alias resolution and the studio fallback live in SkinThemeData so
	// satellite tools resolve stored ids exactly like the Editor.
	const QString resolved = SkinThemeData::resolveId(id);
#define SKIN(name, sheet) if (resolved == QStringLiteral(#name)) return name##Skin();
	EAPO_SKIN_IDS(SKIN)
#undef SKIN
	return studioSkin();
}
}
