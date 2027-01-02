/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <optional>

#include <QString>

// Whether the plug-in that lands when a row's library is replaced is the one the
// row held, so that its saved state still fits. VSTPluginSession drives it;
// EditorLogicTests covers the decision without a plug-in.
class VSTLibraryReplacement
{
public:
	// uniqueId is empty when the row held no loaded plug-in.
	void start(std::optional<int> uniqueId, const QString& fileName);

	struct Landing
	{
		// The saved state belongs to the plug-in that landed.
		bool keepsState = true;
		// A plug-in the row did not hold before. Not one that only came back:
		// the same plug-in from another place, or a missing file found again.
		bool newPlugin = false;
	};
	// uniqueId is empty when nothing loaded. Without a replacement under way
	// nothing changes hands.
	Landing finish(std::optional<int> uniqueId, const QString& fileName);

private:
	struct Held
	{
		std::optional<int> uniqueId;
		QString fileName;
	};
	std::optional<Held> replaced;
};
