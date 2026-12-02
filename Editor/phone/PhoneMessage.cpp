/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneMessage.h"

#include <QAbstractButton>

#include "BottomSheet.h"
#include "PhoneLayout.h"

namespace PhoneMessage
{
QMessageBox::StandardButton ask(QWidget* parent, const QString& title, const QString& text,
	const QString& informative, QMessageBox::StandardButtons buttons, QMessageBox::StandardButton escapeButton)
{
	QWidget* window = parent != nullptr ? parent->window() : nullptr;
	if (window == nullptr)
		return escapeButton;
	// The button words come from Qt's own message box, so they carry the
	// translations Qt ships (Save, Discard, Cancel, Yes, No, OK).
	QMessageBox words;
	words.setStandardButtons(buttons);
	auto* sheet = new BottomSheet(window);
	sheet->setObjectName(QStringLiteral("PhoneMessageSheet"));
	sheet->setTitle(title);
	sheet->addText(text);
	if (!informative.isEmpty())
		sheet->addText(informative);
	QMessageBox::StandardButton answer = escapeButton;
	const QMessageBox::StandardButton order[] = { QMessageBox::Save, QMessageBox::Yes, QMessageBox::Ok,
		QMessageBox::Discard, QMessageBox::No, QMessageBox::Cancel };
	for (const QMessageBox::StandardButton button : order)
	{
		if (!buttons.testFlag(button) || words.button(button) == nullptr)
			continue;
		QString label = words.button(button)->text();
		label.remove(QLatin1Char('&'));
		SheetRow* row = sheet->addRow(label, [&answer, button]() { answer = button; });
		row->setDestructive(button == QMessageBox::Discard);
	}
	sheet->exec();
	return answer;
}

QMessageBox::StandardButton question(QWidget* parent, const QString& title, const QString& text)
{
	if (!PhoneLayout::active())
		return QMessageBox::question(parent, title, text);
	return ask(parent, title, text, QString(), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
}

void critical(QWidget* parent, const QString& title, const QString& text)
{
	if (!PhoneLayout::active())
	{
		QMessageBox::critical(parent, title, text);
		return;
	}
	ask(parent, title, text, QString(), QMessageBox::Ok, QMessageBox::Ok);
}
}
