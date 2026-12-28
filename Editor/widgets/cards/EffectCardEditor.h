/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "Editor/IFilterGUI.h"
#include "EffectCardModel.h"

class AudioKnob;
class EditableValue;
class QLabel;

// The card of the effect commands (Contour, BassShape, TrebleLift, Harmonics,
// StereoWidth) and of Compressor and Limiter: one knob with its caption and
// value per parameter, packed left, and behind them the Deep/Punch switch
// BassShape has.
//
// The object names are the same for all of them, so a skin dresses them once.
// A skin that wants one instrument to differ addresses it by two dynamic
// properties: `effect` on the editor ("contour", "bassshape", "treblelift",
// "harmonics", "stereowidth", "compressor", "limiter") and `parameter` on each
// block, knob, value and the switch ("amount", "compression", "frequency",
// "drive", "from", "width", "above", "threshold", "ratio", "attack",
// "release", "ceiling", "mode").
class EffectCardEditor : public IFilterGUI
{
	Q_OBJECT

public:
	EffectCardEditor(const QString& command, const QString& parameters, QWidget* parent = nullptr);

	void store(QString& command, QString& parameters) override;

private:
	struct Instrument
	{
		EffectParameter parameter{};
		AudioKnob* knob = nullptr;
		EditableValue* value = nullptr;
	};

	QWidget* modeBlock();
	QWidget* instrumentBlock(const EffectParameter& parameter);
	void setFromKnob(const Instrument& instrument, int step);
	void setFromValue(const Instrument& instrument, double value);
	void showKnob(const Instrument& instrument);
	void showValue(const Instrument& instrument);
	QString parameterToolTip(EffectParameterId id) const;
	void commit();

	EffectCardModel model;
	// The engine's message for a line it refuses; hidden once an edit has
	// written a canonical line.
	QLabel* validation = nullptr;
};
