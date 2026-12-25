/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneScreen.h"

// A desktop window does not turn. The host preview's checks read what was
// asked for.
namespace
{
bool held = false;
}

namespace PhoneScreen
{
void holdLandscape()
{
	held = true;
}

void releaseLandscape()
{
	held = false;
}

bool landscapeHeld()
{
	return held;
}
}
