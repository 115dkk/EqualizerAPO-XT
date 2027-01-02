/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later

	Grammar owner for the effects split out of one enhancer (issue #674). Each
	effect is a command of its own: whitespace-separated Key=value settings in
	any order, keys case-insensitive, a missing setting keeps the default given
	here, and an empty line is all defaults.

	Values stay in the units of the config line (percent, Hz, dB), so a card
	can show and write back exactly what was typed. parse() refuses what cannot
	be read (unknown or repeated settings, no number, a non-finite value, a
	negative percentage or frequency, a frequency of 0 where one is needed). A
	value beyond a card's knob is kept, not refused and not clamped.
*/

#pragma once

#include <string>

// Lowers the mids and lifts the highs above a chosen frequency.
struct ContourCommand
{
	double amountPercent = 50.0;
	double frequencyHz = 3500.0;

	bool changesNothing() const { return amountPercent == 0.0; }
	std::wstring serialize() const;
	static bool parse(const std::wstring& command, const std::wstring& text,
		ContourCommand& out, std::wstring* error = nullptr);
};

// Low-end boost. Deep is a wide lift around 50 Hz; Punch is smaller, reaches
// into the low mids and turns the phase by half a turn near 50 Hz.
struct BassShapeCommand
{
	enum class Mode { Deep, Punch };

	Mode mode = Mode::Deep;
	double amountPercent = 30.0;
	// How much the added low end is turned down while it is loud. 100 is the
	// most; serialize() leaves out the 0 of a line without it.
	double compressionPercent = 0.0;

	double boostDb() const;
	bool boostInRange() const;
	bool changesNothing() const { return amountPercent == 0.0; }
	std::wstring serialize() const;
	static bool parse(const std::wstring& command, const std::wstring& text,
		BassShapeCommand& out, std::wstring* error = nullptr);
};

// High boost with a slight dip just below its corner.
struct TrebleLiftCommand
{
	double amountPercent = 30.0;
	double frequencyHz = 8000.0;

	bool changesNothing() const { return amountPercent == 0.0; }
	std::wstring serialize() const;
	static bool parse(const std::wstring& command, const std::wstring& text,
		TrebleLiftCommand& out, std::wstring* error = nullptr);
};

// Adds even harmonics of what lies above From; the signal itself passes
// untouched and undelayed. From=0Hz takes the whole signal. Drive is the level
// into the harmonic generator only: raising it brings harmonics out of quieter
// passages, while Amount scales whatever was generated.
struct HarmonicsCommand
{
	double amountPercent = 30.0;
	double driveDb = 0.0;
	double fromHz = 3000.0;

	bool changesNothing() const { return amountPercent == 0.0; }
	std::wstring serialize() const;
	static bool parse(const std::wstring& command, const std::wstring& text,
		HarmonicsCommand& out, std::wstring* error = nullptr);
};

// Scales the difference between the two channels of each stereo pair. 100% is
// unchanged, 0% is mono. Only what lies above Above changes; 0Hz means all.
struct StereoWidthCommand
{
	double widthPercent = 130.0;
	double aboveHz = 0.0;

	bool changesNothing() const { return widthPercent == 100.0; }
	std::wstring serialize() const;
	static bool parse(const std::wstring& command, const std::wstring& text,
		StereoWidthCommand& out, std::wstring* error = nullptr);
};
