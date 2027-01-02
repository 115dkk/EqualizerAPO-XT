/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "VSTLibraryReplacement.h"

#include <utility>

namespace
{
// A plug-in that gives no ID answers 0, which says as little as no answer.
std::optional<int> known(std::optional<int> uniqueId)
{
	return uniqueId == 0 ? std::nullopt : uniqueId;
}
}

void VSTLibraryReplacement::start(std::optional<int> uniqueId, const QString& fileName)
{
	// A replacement that starts before the previous one landed compares with the
	// plug-in the row started from, not with the one never loaded.
	if (!replaced)
		replaced = Held{known(uniqueId), fileName};
}

VSTLibraryReplacement::Landing VSTLibraryReplacement::finish(std::optional<int> uniqueId, const QString& fileName)
{
	const std::optional<Held> held = std::exchange(replaced, std::nullopt);
	if (!held || (held->uniqueId && uniqueId == held->uniqueId))
		return {};
	return {false, uniqueId.has_value()
		&& (held->uniqueId || fileName.compare(held->fileName, Qt::CaseInsensitive) != 0)};
}
