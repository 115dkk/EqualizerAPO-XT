/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#ifdef _WIN32
#include <Ks.h>
#include <KsMedia.h>
#else
inline constexpr int SPEAKER_FRONT_LEFT = 0x1;
inline constexpr int SPEAKER_FRONT_RIGHT = 0x2;
inline constexpr int SPEAKER_FRONT_CENTER = 0x4;
inline constexpr int SPEAKER_LOW_FREQUENCY = 0x8;
inline constexpr int SPEAKER_BACK_LEFT = 0x10;
inline constexpr int SPEAKER_BACK_RIGHT = 0x20;
inline constexpr int SPEAKER_BACK_CENTER = 0x100;
inline constexpr int SPEAKER_SIDE_LEFT = 0x200;
inline constexpr int SPEAKER_SIDE_RIGHT = 0x400;
inline constexpr int SPEAKER_TOP_CENTER = 0x800;
inline constexpr int SPEAKER_TOP_FRONT_LEFT = 0x1000;
inline constexpr int SPEAKER_TOP_FRONT_CENTER = 0x2000;
inline constexpr int SPEAKER_TOP_FRONT_RIGHT = 0x4000;
inline constexpr int SPEAKER_TOP_BACK_LEFT = 0x8000;
inline constexpr int SPEAKER_TOP_BACK_CENTER = 0x10000;
inline constexpr int SPEAKER_TOP_BACK_RIGHT = 0x20000;

inline constexpr int KSAUDIO_SPEAKER_MONO = SPEAKER_FRONT_CENTER;
inline constexpr int KSAUDIO_SPEAKER_STEREO = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
inline constexpr int KSAUDIO_SPEAKER_QUAD = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT
	| SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
inline constexpr int KSAUDIO_SPEAKER_5POINT1_SURROUND = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT
	| SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT;
inline constexpr int KSAUDIO_SPEAKER_7POINT1_SURROUND = KSAUDIO_SPEAKER_5POINT1_SURROUND
	| SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT;
#endif
