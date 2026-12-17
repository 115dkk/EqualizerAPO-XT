/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QLabel>
#include <QString>

// The line on which a card says why its line is refused, which every skin
// dresses (QLabel#CardValidationMessage). It wraps, and it is shown only
// while it has text; the card places it in its own layout.
inline QLabel* makeCardValidationMessage(QWidget* parent, const QString& text = QString())
{
	QLabel* message = new QLabel(text, parent);
	message->setObjectName(QStringLiteral("CardValidationMessage"));
	message->setWordWrap(true);
	message->setVisible(!text.isEmpty());
	return message;
}
