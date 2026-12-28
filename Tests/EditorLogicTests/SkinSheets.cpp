/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SkinSheets.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

QString SkinSheets::read(const char* relativePath)
{
	QDir repoRoot(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath());
	if (!repoRoot.cdUp() || !repoRoot.cdUp())
		return QString();
	QFile file(repoRoot.filePath(QLatin1String(relativePath)));
	if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
		return QString();
	return QString::fromUtf8(file.readAll());
}

QList<SkinSheets::Rule> SkinSheets::rules(const QString& sheet)
{
	QString text = sheet;
	static const QRegularExpression comment(QStringLiteral("/\\*.*?\\*/"),
		QRegularExpression::DotMatchesEverythingOption);
	text.remove(comment);
	QList<Rule> result;
	int at = 0;
	while (true)
	{
		const int open = text.indexOf(QLatin1Char('{'), at);
		if (open < 0)
			break;
		Rule rule;
		for (const QString& selector : text.mid(at, open - at).split(QLatin1Char(',')))
		{
			const QString simplified = selector.simplified();
			if (!simplified.isEmpty())
				rule.selectors.append(simplified);
		}
		const int close = text.indexOf(QLatin1Char('}'), open);
		rule.body = text.mid(open + 1, close < 0 ? -1 : close - open - 1).simplified();
		result.append(rule);
		if (close < 0)
			break;
		at = close + 1;
	}
	return result;
}
