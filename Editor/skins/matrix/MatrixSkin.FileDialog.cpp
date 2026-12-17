/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "MatrixSkin.h"

#include <QFileDialog>

void MatrixSkin::styleFileDialog(QFileDialog* dialog, const SkinTokens& tokens) const
{
	// Use the shared navigation icons tinted with the skin's text color.
	ISkin::styleFileDialog(dialog, tokens);
}
