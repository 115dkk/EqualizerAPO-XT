/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QMessageBox>

// Message boxes a phone user can reach, asked as a BottomSheet with the same
// title, text and buttons (docs/PhoneLayout.md). Outside phone mode each
// call is the QMessageBox call of the same name, unchanged, so call sites
// read as they did.
namespace PhoneMessage
{
// The sheet behind the calls below: title, text (and an optional second
// paragraph), one row per standard button in the order given. Discard is
// drawn in the skin's danger ink. A tap on the scrim or Back answers
// escapeButton.
QMessageBox::StandardButton ask(QWidget* parent, const QString& title, const QString& text,
	const QString& informative, QMessageBox::StandardButtons buttons, QMessageBox::StandardButton escapeButton);

QMessageBox::StandardButton question(QWidget* parent, const QString& title, const QString& text);
void critical(QWidget* parent, const QString& title, const QString& text);
}
