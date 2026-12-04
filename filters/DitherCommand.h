/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <string>

enum class DitherAlgorithm
{
	Off,
	Tpdf,
	Njad,
	Naturalize
};

struct DitherDepthDecision
{
	unsigned depth = 0;
	std::wstring reason;
};

// Plain, Qt-free owner of the Dither config-line grammar.
struct DitherCommand
{
	DitherAlgorithm algorithm = DitherAlgorithm::Off;
	// Zero selects the output device's PCM depth. Explicit depths are 8..32.
	unsigned depth = 0;
	bool valid = false;
	std::wstring error;

	// Returns false only when command is not "Dither". A Dither line always
	// returns true and records malformed input in valid/error.
	static bool parse(const std::wstring& command, const std::wstring& parameters,
		DitherCommand& out);

	// Canonical parameter text: "TPDF 24", "NJAD auto", "Naturalize 16",
	// or "Off".
	std::wstring serialize() const;
};

const wchar_t* ditherAlgorithmName(DitherAlgorithm algorithm);

// Resolves an explicit or automatic request without consulting engine state.
// A zero result means that no dither filter should be emitted.
DitherDepthDecision resolveDitherDepth(unsigned requestedDepth, unsigned outputPcmBits);
