/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <stdint.h>

/* Both endpoints are little endian. No native pointer or size_t crosses a pipe. */
#define EAPO_WINE_HOST_MAGIC UINT32_C(0x32485745)
#define EAPO_WINE_HOST_VERSION UINT32_C(2)

typedef struct
{
	uint32_t magic, version, frames, channels;
	int32_t latencyFrames, status;
	uint32_t periods;
} WineHostHello;

typedef struct
{
	uint32_t seq, frames;
} WineHostBlock;

typedef struct
{
	uint32_t seq;
	int32_t status, latencyFrames;
	uint32_t reserved;
} WineHostReply;
