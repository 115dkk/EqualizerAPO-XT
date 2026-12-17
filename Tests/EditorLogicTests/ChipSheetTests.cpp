/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The chip rules of the ten skin sheets. #655 added the SpatialObjects
	card's chips to the Dither chips' selector groups by text replacement,
	and the replacement cut the Dither selectors' state conditions and left
	the SpatialChip selectors without their FilterCardRow ancestor: the
	default skin stopped showing which Dither chip is chosen, and the gallery
	passed (audit #669 TD-120). These tests read the sheets from the source
	tree.
*/

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include "EditorLogicTestSupport.h"

namespace
{
const char* const chipSheets[] = {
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

QString readSheet(const char* relative)
{
	QDir repoRoot(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath());
	if (!repoRoot.cdUp() || !repoRoot.cdUp())
		return QString();
	QFile file(repoRoot.filePath(QLatin1String(relative)));
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
		return QString();
	return QString::fromUtf8(file.readAll());
}

// The selector groups of a sheet, each split at its commas and trimmed. A
// group is the text in front of a declaration block; comments are removed
// first. Sheets nest no blocks.
QList<QStringList> selectorGroups(const QString& sheet)
{
	QString text = sheet;
	static const QRegularExpression comment(QStringLiteral("/\\*.*?\\*/"),
		QRegularExpression::DotMatchesEverythingOption);
	text.remove(comment);
	QList<QStringList> groups;
	int at = 0;
	while (true)
	{
		const int open = text.indexOf(QLatin1Char('{'), at);
		if (open < 0)
			break;
		QStringList selectors;
		for (const QString& selector : text.mid(at, open - at).split(QLatin1Char(',')))
		{
			const QString simplified = selector.simplified();
			if (!simplified.isEmpty())
				selectors.append(simplified);
		}
		groups.append(selectors);
		const int close = text.indexOf(QLatin1Char('}'), open);
		if (close < 0)
			break;
		at = close + 1;
	}
	return groups;
}
}

TEST_CASE(EditorLogicTests, testChipSheetsDressDitherAndSpatialChipsAlike)
{
	const QLatin1String dither("#DitherChip");
	const QLatin1String spatial("#SpatialChip");
	for (const char* path : chipSheets)
	{
		const QString sheet = readSheet(path);
		requireTrue(!sheet.isEmpty(), QStringLiteral("sheet can be read: ") + QLatin1String(path));
		int pairedGroups = 0;
		for (const QStringList& group : selectorGroups(sheet))
		{
			bool hasDither = false;
			bool hasSpatial = false;
			for (const QString& selector : group)
			{
				hasDither = hasDither || selector.contains(dither);
				hasSpatial = hasSpatial || selector.contains(spatial);
			}
			if (!hasDither || !hasSpatial)
				continue;
			pairedGroups++;
			// Every selector of one chip has its twin for the other chip:
			// the same ancestors, the same states, in the same order.
			for (const QString& selector : group)
			{
				QString twin;
				if (selector.contains(dither))
					twin = QString(selector).replace(dither, spatial);
				else if (selector.contains(spatial))
					twin = QString(selector).replace(spatial, dither);
				else
					continue;
				expectTrue(group.contains(twin), QStringLiteral("%1: '%2' has no twin '%3'")
					.arg(QLatin1String(path), selector, twin));
			}
		}
		expectTrue(pairedGroups > 0, QStringLiteral("%1 names both chips in some group").arg(QLatin1String(path)));
	}
}
