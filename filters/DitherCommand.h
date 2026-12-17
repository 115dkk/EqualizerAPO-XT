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

// Why a Dither line was refused, beside the English message the engine
// logs, so the Editor can show the reason in the interface language.
enum class DitherProblem
{
	None,
	MissingAlgorithm,
	TooManyParts,
	UnknownAlgorithm,
	DepthOutOfRange
};

// The explicit depths a line can name, in bits.
constexpr unsigned ditherMinDepth = 8;
constexpr unsigned ditherMaxDepth = 32;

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
	DitherProblem problem = DitherProblem::None;

	// Legacy three-argument contract:
	// Returns false only when command is not "Dither". A Dither line always
	// returns true and records malformed input in valid/error.

	// audit #669 TD-48: the factory checks the keyword first. A false
	// result then rejects the line, regardless of the error text.
	static bool parse(const std::wstring& command, const std::wstring& parameters,
		DitherCommand& out, std::wstring& error);

	// Canonical parameter text: "TPDF 24", "NJAD auto", "Naturalize 16",
	// or "Off".
	std::wstring serialize() const;
};

const wchar_t* ditherAlgorithmName(DitherAlgorithm algorithm);

// Resolves an explicit or automatic request without consulting engine state.
// A zero result means that no dither filter should be emitted.
// sharedModeRender is true for the APO on a playback endpoint, whose output
// the Windows audio engine converts to the device's PCM format afterwards.
// At 16 bits that conversion applies TPDF dither of its own (measured by the
// capture gate's quantization phase, PR #604), so a second dither there
// only adds noise: the maintainer decided it is skipped with a log line.
DitherDepthDecision resolveDitherDepth(unsigned requestedDepth, unsigned outputPcmBits,
	bool sharedModeRender = false);
