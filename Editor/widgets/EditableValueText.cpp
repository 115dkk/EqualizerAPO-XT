/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditableValueText.h"

bool parseEditableValueText(const QString& text, const QLocale& fallbackLocale, double* value)
{
	// The C locale takes a comma before three digits for a thousands separator,
	// so "1,023" typed where the comma is the decimal mark became 1023.
	QLocale written = QLocale::c();
	written.setNumberOptions(written.numberOptions() | QLocale::RejectGroupSeparator);
	bool ok = false;
	double parsed = written.toDouble(text, &ok);
	if (!ok)
		parsed = fallbackLocale.toDouble(text, &ok);
	if (ok && value != nullptr)
		*value = parsed;
	return ok;
}
