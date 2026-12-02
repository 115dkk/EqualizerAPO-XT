/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifdef _MSC_VER
#define EAPO_FORCE_INLINE __forceinline
#else
#define EAPO_FORCE_INLINE inline __attribute__((always_inline))
#endif
