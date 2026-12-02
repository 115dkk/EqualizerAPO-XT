/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifdef _WIN32
#include "runtime/ipc/SendRingWin32.h"
namespace eapo::ipc::send { using SendRingPlatform = SendRingWin32; }
#else
#include "runtime/ipc/SendRingPosix.h"
namespace eapo::ipc::send { using SendRingPlatform = SendRingPosix; }
#endif
