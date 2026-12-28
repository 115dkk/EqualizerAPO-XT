/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	EffectCardModel is the state behind the cards of Contour, BassShape,
	TrebleLift, Harmonics, StereoWidth, Compressor and Limiter, kept
	Qt-widget-free so EditorLogicTests can pin the written bytes. It hides
	which command the line is, the engine's codecs (filters/EffectCommands and
	filters/DynamicsCommand) and how a knob's steps stand for values: the card
	walks parameters() and asks for a value, a knob step or a line.

	A line the engine refuses still opens the card, on the command's defaults
	and with the engine's message; the first edit writes a canonical line and
	clears it. A value beyond the knob's range pegs the knob and is kept
	exactly. An edit changes the one parameter it names.
*/

#pragma once

#include <variant>

#include <QList>
#include <QString>

#include "filters/DynamicsCommand.h"
#include "filters/EffectCommands.h"

enum class EffectParameterId { Amount, Compression, Frequency, Drive, From, Width, Above,
	Threshold, Ratio, Attack, Release, Ceiling };

struct EffectParameter
{
	EffectParameterId id = EffectParameterId::Amount;
	// The `parameter` property of the parameter's widgets ("amount").
	const char* name = "";
	const char* unit = "";
	int decimals = 0;
	int knobMinimum = 0;
	int knobMaximum = 0;
	// The neutral value stands at the centre of the knob's range.
	bool bipolar = false;
};

class EffectCardModel
{
public:
	// command is one of the seven keywords.
	EffectCardModel(const QString& command, const QString& parameters);

	// The command keyword as the line spells it ("BassShape").
	QString command() const;
	// The `effect` property of the card ("bassshape"), which is also the
	// command's card type.
	QString effect() const;
	// The engine's message for a refused line; empty once the line is valid.
	const QString& error() const;

	// The knobs in display order.
	QList<EffectParameter> parameters() const;
	double value(EffectParameterId id) const;
	// The value a double-click on the knob restores.
	double defaultValue(EffectParameterId id) const;
	int knobStep(EffectParameterId id) const;
	// The decimals the card shows the value with: the parameter's own, or up
	// to two when the line spells a fraction those would hide ("33.5 %").
	int displayDecimals(EffectParameterId id) const;

	// Both answer whether the line changed. A typed value is clamped only at
	// what the engine refuses; one that is not a number changes nothing. A
	// knob writes the values its card shows, so a turn leaves no fraction the
	// display hides.
	bool setValue(EffectParameterId id, double value);
	bool setKnobStep(EffectParameterId id, int step);

	// BassShape alone has a mode.
	bool hasMode() const;
	BassShapeCommand::Mode mode() const;
	bool setMode(BassShapeCommand::Mode mode);

	// Canonical parameter text through the codec's serialize().
	QString serialize() const;

private:
	using Command = std::variant<ContourCommand, BassShapeCommand, TrebleLiftCommand,
		HarmonicsCommand, StereoWidthCommand, DynamicsCommand>;

	bool edited(bool valueChanged);

	Command current;
	QString problem;
};
