/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The card roles and the effect cards' names in the ten skin sheets. A sheet
	that misses one fails without a word: a container is painted opaque, a
	caption falls back to the body face, and a row's knob keeps the card's
	74 px and makes the row taller than its neighbours.
*/

#include "SkinSheets.h"

#include "EditorLogicTestSupport.h"

TEST_CASE(EditorLogicTests, testCardRolesAndEffectCardNamesAreDressedInEverySheet)
{
	const QStringList transparent = {
		QStringLiteral("QWidget[cardRole=\"root\"]"),
		QStringLiteral("QWidget[cardRole=\"block\"]"),
	};
	const QStringList captions = {
		QStringLiteral("QLabel[cardRole=\"valueCaption\"]"),
		QStringLiteral("QLabel[cardRole=\"fieldCaption\"]"),
	};
	for (const char* path : SkinSheets::paths)
	{
		const QString sheetName = QLatin1String(path);
		const QList<SkinSheets::Rule> rules = SkinSheets::rules(SkinSheets::read(path));
		requireTrue(!rules.isEmpty(), "sheet can be read: " + sheetName);
		const auto dresses = [&rules](const QString& selector, const QString& property) {
			for (const SkinSheets::Rule& rule : rules)
				if (rule.selectors.contains(selector) && rule.body.contains(property))
					return true;
			return false;
		};
		for (const QString& selector : transparent)
			expectTrue(dresses(selector, QStringLiteral("background: transparent")),
				QStringLiteral("%1 sets %2 transparent").arg(sheetName, selector));
		for (const QString& selector : captions)
			expectTrue(dresses(selector, QStringLiteral("color: @MUTED@")),
				QStringLiteral("%1 gives %2 its ink").arg(sheetName, selector));
		expectTrue(dresses(QStringLiteral("QFrame#FilterCardRow[inlineRow=\"true\"] AudioKnob#EffectCardKnob"),
			QStringLiteral("max-height: 66px")), sheetName + " sizes the knob for a row");
	}
}
