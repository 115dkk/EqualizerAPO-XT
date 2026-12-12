/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

namespace eapo::bench
{
// Returns the private bytes currently committed by this process, or zero when
// the operating system does not provide them.
unsigned long long processPrivateBytes();
}
