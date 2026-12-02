/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <atomic>

namespace platform::posix
{
struct ShutdownSignal
{
	std::atomic<bool> requested{false};
};
}
