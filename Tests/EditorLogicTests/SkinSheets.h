/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// The ten skin sheets, read from the source tree for the tests that check
// what they select.
namespace SkinSheets
{
inline constexpr const char* paths[] = {
	"Editor/skins/studio/qss/studio_dark.qss",
	"Editor/skins/studio/qss/studio_light.qss",
	"Editor/skins/minimal/qss/precision_dark.qss",
	"Editor/skins/minimal/qss/precision_light.qss",
	"Editor/skins/flat/qss/flat_dark.qss",
	"Editor/skins/flat/qss/flat_light.qss",
	"Editor/skins/rack/qss/rack_dark.qss",
	"Editor/skins/rack/qss/rack_light.qss",
	"Editor/skins/matrix/qss/matrix_dark.qss",
	"Editor/skins/matrix/qss/matrix_light.qss",
};

// One rule: its selectors, split at the commas and simplified, and the
// simplified text of its declaration block.
struct Rule
{
	QStringList selectors;
	QString body;
};

// Empty when the sheet cannot be read.
QString read(const char* relativePath);
// Comments are removed first. Sheets nest no blocks.
QList<Rule> rules(const QString& sheet);
}
