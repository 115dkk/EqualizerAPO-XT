/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "PreampCardEditor.h"

#include <cmath>

#include <QLabel>
#include <QLocale>

#include "Editor/InterfacePreferences.h"
#include "Editor/widgets/AudioKnob.h"
#include "Editor/widgets/EditableValue.h"
#include "filters/PreampCommand.h"

namespace
{
// Bounds for directly typed values; the knob itself only spans the
// user-configured EditorSettings::knobGainRange() so a small turn stays a small
// change.
constexpr double MinimumGain = -100.0;
constexpr double MaximumGain = 100.0;
constexpr double GainStep = 0.1;

int gainToKnobValue(double gain)
{
	return static_cast<int>(std::round(gain / GainStep));
}

double knobValueToGain(int value)
{
	return value * GainStep;
}
}

PreampCardEditor::PreampCardEditor(double dbGain, QWidget* parent)
	: ScalarKnobCardEditor(parent)
{
	EditableValue* editableValue = new EditableValue(this);
	editableValue->setObjectName(QStringLiteral("PreampCardValue"));
	editableValue->setUnit(QStringLiteral("dB"));
	connect(editableValue, &EditableValue::valueChanged, this, &PreampCardEditor::valueChanged);
	QLabel* caption = new QLabel(tr("Gain"), this);
	caption->setObjectName(QStringLiteral("PreampCardCaption"));
	caption->setProperty("cardRole", QStringLiteral("valueCaption"));
	const double knobRange = EditorSettings::knobGainRange();
	initializeScalarCard(QStringLiteral("PreampCardEditor"), QStringLiteral("PreampCardKnob"),
		QStringLiteral("PreampCardValueBlock"), caption, editableValue, QString(), true,
		gainToKnobValue(-knobRange), gainToKnobValue(knobRange));
	connect(scalarKnob(), &AudioKnob::valueChanged, this, &PreampCardEditor::knobChanged);
	// A double-click on the knob is the neutral gain, the template's 0 dB.
	connect(scalarKnob(), &AudioKnob::resetRequested, this, [this]() { setGain(0.0, true); });

	setGain(dbGain, false);
}

PreampCardEditor::PreampCardEditor(const QString& dynamicParameters, QWidget* parent)
	: ScalarKnobCardEditor(parent)
{
	QLabel* caption = new QLabel(tr("Gain"), this);
	caption->setObjectName(QStringLiteral("PreampCardCaption"));
	caption->setProperty("cardRole", QStringLiteral("valueCaption"));
	const double knobRange = EditorSettings::knobGainRange();
	initializeScalarCard(QStringLiteral("PreampCardEditor"), QStringLiteral("PreampCardKnob"),
		QStringLiteral("PreampCardValueBlock"), caption, nullptr, dynamicParameters, true,
		gainToKnobValue(-knobRange), gainToKnobValue(knobRange));
}

void PreampCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Preamp");
	// Dynamic mode reproduces the expression verbatim - the card never
	// writes a computed number over it. (Nothing emits updateModel in that
	// mode, so this is belt and braces.)
	if (isDynamic())
	{
		parameters = dynamicParameters();
		return;
	}

	// Preserve the codec's precision even when the knob displays only one decimal.
	PreampCommand cmd;
	cmd.dbGain = currentGain;
	cmd.valid = true;
	cmd.noOp = std::abs(currentGain) < 1e-9;
	parameters = QString::fromStdWString(cmd.serialize());
}

void PreampCardEditor::knobChanged(int value)
{
	setGain(knobValueToGain(value), true);
}

void PreampCardEditor::valueChanged(double value)
{
	setGain(value, true);
}

void PreampCardEditor::setGain(double value, bool notify)
{
	currentGain = qBound(MinimumGain, value, MaximumGain);
	const int knobValue = gainToKnobValue(currentGain);
	synchronizeScalar(currentGain, knobValue, gainText(), notify);
}

QString PreampCardEditor::gainText() const
{
	return QLocale::c().toString(currentGain, 'f', 1);
}

#include "CardCreators.h"

#include "filters/ExpressionCommand.h"

IFilterGUI* CardEditors::createPreamp(FilterTable*, const QString& command, const QString& parameters)
{
	// An inline `expression` gain opens the dynamic card (token instead of a
	// number, knob powered down) so no interaction can overwrite the
	// expression with a parsed 0.0.
	if (InlineExpression::containsExpression(parameters.toStdWString()))
		return new PreampCardEditor(parameters);

	// Read the number through the engine's own parse routine. The card's former
	// regex took only the first "-?digits(.digits)?" run, so it read "-6,5 dB"
	// as -6 and "1e1 dB" as 1 while the engine read -6.5 and 10; one knob touch
	// then wrote the card's misreading back over the line. A malformed value
	// yields no card, matching the legacy reader: the line stays raw text
	// instead of silently becoming 0 dB.
	std::wstring wideCommand = command.toStdWString();
	std::wstring wideParameters = parameters.toStdWString();
	PreampCommand cmd;
	if (!PreampCommand::parse(wideCommand, wideParameters, cmd) || !cmd.valid)
		return nullptr;
	return new PreampCardEditor(cmd.dbGain);
}
