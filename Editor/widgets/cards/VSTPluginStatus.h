/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <optional>

#include <QString>

#include "vst/AbstractLibrary.h"

// The outcome of the last load attempt or panel opening.
struct VSTPluginStatus
{
	// The loaded plug-in's name, or why loading or opening failed.
	QString text;
	bool critical = false;
	// No library selected, or the file is not there. The card shows it as a
	// state; the legacy row names it in the text.
	bool libraryMissing = false;
	// The library is being loaded on the loader thread. The text stays empty;
	// the row decides how to present the transient state.
	bool loading = false;

	// name is empty when the library loaded but no instance came up.
	static VSTPluginStatus loaded(AbstractLibrary::InitializeResult result, const std::optional<QString>& name,
		bool card);
};
