/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The chip rules of the ten skin sheets. #655 added the SpatialObjects
	card's chips to the Dither chips' selector groups by text replacement,
	and the replacement cut the Dither selectors' state conditions and left
	the SpatialChip selectors without their FilterCardRow ancestor: the
	default skin stopped showing which Dither chip is chosen, and the gallery
	passed (audit #669 TD-120). The chips now carry one handle the sheets
	select (audit #669 C2), and this test keeps it the only way a chip rule
	is written. It reads the sheets from the source tree.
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

TEST_CASE(EditorLogicTests, testChipSheetsDressChipRowsThroughOneHandle)
{
	// The chips of the Stage, Dither and SpatialObjects cards carry one
	// handle (ChipRows, chipRow=true). A rule names a chip by its object name
	// only for a deliberate difference of one card: Rack draws the capture
	// stage chip as a recessed well (#StageChip[stage="capture"]). Writing a
	// chip rule once per name is how #655 broke the Dither chips' rules.
	static const QRegularExpression byName(
		QStringLiteral("#(StageChip|DitherChip|SpatialChip)(?![A-Za-z0-9_])(\\[stage=)?"));
	const QString handle = QStringLiteral("QToolButton[chipRow=\"true\"]");
	for (const char* path : chipSheets)
	{
		const QString sheet = readSheet(path);
		requireTrue(!sheet.isEmpty(), QStringLiteral("sheet can be read: ") + QLatin1String(path));
		bool restRule = false;
		bool checkedRule = false;
		for (const QStringList& group : selectorGroups(sheet))
		{
			for (const QString& selector : group)
			{
				for (QRegularExpressionMatchIterator it = byName.globalMatch(selector); it.hasNext();)
				{
					const QRegularExpressionMatch match = it.next();
					const bool captureStage = match.captured(1) == QLatin1String("StageChip") && !match.captured(2).isEmpty();
					expectTrue(captureStage, QStringLiteral("%1: '%2' names a chip instead of the chipRow handle")
						.arg(QLatin1String(path), selector));
				}
				restRule = restRule || selector == handle;
				checkedRule = checkedRule || (selector.startsWith(handle) && selector.contains(QLatin1String(":checked")));
			}
		}
		expectTrue(restRule, QStringLiteral("%1 dresses the chips at rest through the handle").arg(QLatin1String(path)));
		expectTrue(checkedRule, QStringLiteral("%1 dresses the chosen chip through the handle").arg(QLatin1String(path)));
	}
}
