/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>

// Grammar owner of the "LinkwitzTransform:" config line, shared by the engine
// factory and the Editor GUI.
//
// A Linkwitz transform reshapes a second-order source system (a driver in a
// closed box: resonance f0 with Q0) into a second-order target system
// (resonance fp with Qp), typically to extend the bass by moving the system
// resonance down.
struct LinkwitzTransformCommand
{
	double f0 = 0.0;
	double q0 = 0.0;
	double fp = 0.0;
	double qp = 0.0;

	std::wstring serialize() const;
	// All four values must be present, finite and positive; anything else
	// returns false and fills *error with the reason.
	static bool parse(const std::wstring& command, const std::wstring& text,
		LinkwitzTransformCommand& out, std::wstring* error = nullptr);
};
