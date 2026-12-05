/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QStringList>

// Checks how a finger scrolls the phone shell (docs/PhoneLayout.md, "Scrolling
// with a finger") with synthetic touches. Nothing handles the touches, so Qt
// turns them into mouse events, as it does on the phone. Each scenario prints
// one line, PHONE_TOUCH ok <scenario> or PHONE_TOUCH FAIL <scenario>: <what>.
namespace PhoneTouchCheck
{
// --phone-touch-check [--touch-gesture]
// --touch-gesture grabs Qt's touch gesture with its default properties for the
// list and the card column, as the shell did before PhoneScroll; the scenarios
// that drag across a control are expected to fail then.
// Returns 0 when every scenario passed and 1 when one failed.
int run(const QStringList& arguments);
}
