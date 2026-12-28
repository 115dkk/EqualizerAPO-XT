/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "CardValidationMessage.h"
#include "EffectCardEditor.h"
#include "Editor/phone/PhoneReflow.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "Editor/widgets/AudioKnob.h"
#include "Editor/widgets/EditableValue.h"
#include "Editor/widgets/FlowLayout.h"
#include "Editor/widgets/SegmentedControl.h"

namespace
{
// Every container of a card body has a name the sheets set transparent; an
// unnamed one comes out as an opaque rectangle behind the chrome.
QWidget* makeBlock(QWidget* parent, const char* objectName, const char* parameter)
{
	QWidget* block = new QWidget(parent);
	block->setObjectName(QLatin1String(objectName));
	block->setProperty("parameter", QLatin1String(parameter));
	return block;
}

QLabel* makeCaption(QWidget* parent, const FieldCaptionText& text)
{
	QLabel* caption = new QLabel(SkinManager::instance()->fieldCaption(text), parent);
	caption->setObjectName(QStringLiteral("EffectCardCaption"));
	return caption;
}

FieldCaptionText parameterCaption(EffectParameterId id)
{
	switch (id)
	{
	case EffectParameterId::Amount:
		//: Caption over an effect card's main knob, in percent.
		return { QStringLiteral("AMOUNT"), EffectCardEditor::tr("Amount") };
	case EffectParameterId::Compression:
		//: Caption over the Bass shape card's second knob, in percent: how
		//: much the added bass is turned down while it is loud, as an audio
		//: compressor does. Not file compression.
		return { QStringLiteral("COMP"), EffectCardEditor::tr("Compression") };
	case EffectParameterId::Frequency:
		//: Caption over the knob of the frequency an effect starts at.
		return { QStringLiteral("FREQ"), EffectCardEditor::tr("Frequency") };
	case EffectParameterId::Drive:
		//: Caption over the Harmonics card's knob for the level into the
		//: harmonic generator, in dB.
		return { QStringLiteral("DRIVE"), EffectCardEditor::tr("Drive") };
	case EffectParameterId::From:
		//: Caption over the Harmonics card's frequency knob: harmonics are
		//: made from what lies above this frequency ("from 3000 Hz up").
		return { QStringLiteral("FROM"), EffectCardEditor::tr("From") };
	case EffectParameterId::Width:
		//: Caption over the Stereo width card's main knob, in percent.
		return { QStringLiteral("WIDTH"), EffectCardEditor::tr("Width") };
	case EffectParameterId::Above:
		//: Caption over the Stereo width card's frequency knob: only what
		//: lies above this frequency is widened ("above 200 Hz").
		return { QStringLiteral("ABOVE"), EffectCardEditor::tr("Above") };
	case EffectParameterId::Threshold:
		//: Caption over the Compressor card's knob for the level above which
		//: the sound is turned down, in dB.
		return { QStringLiteral("THRESHOLD"), EffectCardEditor::tr("Threshold") };
	case EffectParameterId::Ratio:
		//: Caption over the Compressor card's knob for how strongly it turns
		//: the sound down ("3 : 1").
		return { QStringLiteral("RATIO"), EffectCardEditor::tr("Ratio") };
	case EffectParameterId::Attack:
		//: Caption over the Compressor card's knob for how fast it reacts to a
		//: louder sound, in ms.
		return { QStringLiteral("ATTACK"), EffectCardEditor::tr("Attack") };
	case EffectParameterId::Release:
		//: Caption over the Compressor and Limiter cards' knob for how fast the
		//: level comes back after a loud sound, in ms.
		return { QStringLiteral("RELEASE"), EffectCardEditor::tr("Release") };
	case EffectParameterId::Ceiling:
		//: Caption over the Limiter card's knob for the level no sample goes
		//: over, in dB.
		return { QStringLiteral("CEILING"), EffectCardEditor::tr("Ceiling") };
	}
	return {};
}
}

EffectCardEditor::EffectCardEditor(const QString& command, const QString& parameters, QWidget* parent)
	: IFilterGUI(parent), model(command, parameters)
{
	setObjectName(QStringLiteral("EffectCardEditor"));
	setProperty("effect", model.effect());
	setAttribute(Qt::WA_StyledBackground, true);

	QVBoxLayout* mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(0, 0, 0, 0);
	mainLayout->setSpacing(10);

	validation = makeCardValidationMessage(this, model.error());
	mainLayout->addWidget(validation);

	const QList<EffectParameter> knobs = model.parameters();
	// The compressor's four knobs are wider than a one-line row or a phone.
	// They then stand two and two, the level's over the time's, instead of
	// behind a scroll bar.
	if (knobs.size() > 3)
	{
		FlowLayout* columns = new FlowLayout(0, 24, 10);
		columns->setLinesCentred(true);
		columns->setColumnsAligned(true);
		for (const EffectParameter& parameter : knobs)
			columns->addWidget(instrumentBlock(parameter));
		mainLayout->addLayout(columns);
		return;
	}

	QHBoxLayout* row = new QHBoxLayout();
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(24);
	for (const EffectParameter& parameter : knobs)
		row->addWidget(instrumentBlock(parameter));
	// After the knobs, as the all-pass card's Order is: every effect card then
	// opens with its main knob in the same place.
	if (model.hasMode())
		row->addWidget(modeBlock(), 0, Qt::AlignVCenter);
	row->addStretch(1);
	// A phone wraps the blocks onto as many lines as its width needs.
	if (QWidget* wrapped = PhoneReflow::wrap(row, this, 24, 12))
		mainLayout->addWidget(wrapped);
	else
		mainLayout->addLayout(row);
}

QWidget* EffectCardEditor::modeBlock()
{
	QWidget* block = makeBlock(this, "EffectCardParamBlock", "mode");
	block->setToolTip(tr("Deep is a wide lift around 50 Hz; Punch is smaller and reaches into the low mids."));
	QVBoxLayout* layout = new QVBoxLayout(block);
	layout->setContentsMargins(0, 0, 0, 0);
	//: Caption over the Bass shape card's Deep/Punch switch.
	QLabel* caption = makeCaption(block, { QStringLiteral("MODE"), tr("Mode") });
	// Centred over the compact switch, as the all-pass card's Order is; the
	// knobs' captions hang left over their wide value fields.
	caption->setAlignment(Qt::AlignCenter);
	layout->addWidget(caption);
	SegmentedControl* segment = new SegmentedControl(block);
	segment->setObjectName(QStringLiteral("EffectCardModeSegment"));
	segment->setProperty("parameter", QStringLiteral("mode"));
	//: A mode of the Bass shape card: a deep, wide bass lift. Short: it is
	//: one half of a two-way switch.
	const QString deep = tr("Deep");
	//: A mode of the Bass shape card: a tight, punchy bass. Short: it is
	//: one half of a two-way switch.
	const QString punch = tr("Punch");
	segment->setLabels({ deep, punch });
	segment->setCurrentIndex(model.mode() == BassShapeCommand::Mode::Punch ? 1 : 0);
	connect(segment, &SegmentedControl::currentIndexChanged, this, [this](int index) {
		if (model.setMode(index == 1 ? BassShapeCommand::Mode::Punch : BassShapeCommand::Mode::Deep))
			commit();
	});
	layout->setSpacing(segment->captionSpacing());
	layout->addWidget(segment);
	block->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
	return block;
}

QWidget* EffectCardEditor::instrumentBlock(const EffectParameter& parameter)
{
	const QString name = QLatin1String(parameter.name);
	Instrument instrument{ parameter };

	// The tooltip belongs to the block, so it answers over the knob, the
	// caption and the value alike.
	QWidget* block = makeBlock(this, "EffectCardParamBlock", parameter.name);
	block->setToolTip(parameterToolTip(parameter.id));
	QHBoxLayout* layout = new QHBoxLayout(block);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(14);

	instrument.knob = new AudioKnob(block);
	instrument.knob->setObjectName(QStringLiteral("EffectCardKnob"));
	instrument.knob->setProperty("parameter", name);
	instrument.knob->setBipolar(parameter.bipolar);
	instrument.knob->setRange(parameter.knobMinimum, parameter.knobMaximum);
	instrument.knob->setSingleStep(1);
	instrument.knob->setPageStep(10);
	layout->addWidget(instrument.knob, 0, Qt::AlignVCenter);

	QWidget* valueBlock = makeBlock(block, "EffectCardValueBlock", parameter.name);
	rowBody.valueBlocks.append(valueBlock);
	QVBoxLayout* valueLayout = new QVBoxLayout(valueBlock);
	valueLayout->setContentsMargins(0, 0, 0, 0);
	valueLayout->setSpacing(6);
	valueLayout->addWidget(makeCaption(valueBlock, parameterCaption(parameter.id)));
	instrument.value = new EditableValue(valueBlock);
	instrument.value->setObjectName(QStringLiteral("EffectCardValue"));
	instrument.value->setProperty("parameter", name);
	instrument.value->setUnit(QLatin1String(parameter.unit));
	instrument.value->setDecimals(parameter.decimals);
	valueLayout->addWidget(instrument.value);
	layout->addWidget(valueBlock, 0, Qt::AlignVCenter);

	showKnob(instrument);
	showValue(instrument);
	connect(instrument.knob, &AudioKnob::valueChanged, this,
		[this, instrument](int step) { setFromKnob(instrument, step); });
	connect(instrument.knob, &AudioKnob::resetRequested, this,
		[this, instrument] { setFromValue(instrument, model.defaultValue(instrument.parameter.id)); });
	connect(instrument.value, &EditableValue::valueChanged, this,
		[this, instrument](double value) { setFromValue(instrument, value); });
	return block;
}

void EffectCardEditor::store(QString& command, QString& parameters)
{
	command = model.command();
	parameters = model.serialize();
}

void EffectCardEditor::setFromKnob(const Instrument& instrument, int step)
{
	// The knob keeps the step it was turned to: several steps can show the
	// same whole number, and seating the knob on that number's own step
	// would hold back a turn by key or wheel.
	const bool changed = model.setKnobStep(instrument.parameter.id, step);
	showValue(instrument);
	if (changed)
		commit();
}

void EffectCardEditor::setFromValue(const Instrument& instrument, double value)
{
	const bool changed = model.setValue(instrument.parameter.id, value);
	showKnob(instrument);
	showValue(instrument);
	if (changed)
		commit();
}

void EffectCardEditor::showKnob(const Instrument& instrument)
{
	const QSignalBlocker blocker(instrument.knob);
	instrument.knob->setValue(model.knobStep(instrument.parameter.id));
}

void EffectCardEditor::showValue(const Instrument& instrument)
{
	const double value = model.value(instrument.parameter.id);
	const int decimals = model.displayDecimals(instrument.parameter.id);
	instrument.knob->setValueText(QLocale::c().toString(value, 'f', decimals));
	const QSignalBlocker blocker(instrument.value);
	instrument.value->setDecimals(decimals);
	instrument.value->setValue(value);
}

QString EffectCardEditor::parameterToolTip(EffectParameterId id) const
{
	const QString effect = model.effect();
	switch (id)
	{
	case EffectParameterId::Amount:
		if (effect == QLatin1String("contour"))
			return tr("How much the mids are lowered and the highs lifted.");
		if (effect == QLatin1String("harmonics"))
			return tr("How loud the added harmonics are.");
		if (effect == QLatin1String("treblelift"))
			return tr("How much the highs are lifted.");
		return tr("How much the low end is boosted.");
	case EffectParameterId::Compression:
		return tr("Turns the added bass down while it is loud, so that heavy notes do not stick out. The rest of the sound stays as it is; 0% is off.");
	case EffectParameterId::Frequency:
		return tr("The frequency from which the highs are lifted.");
	case EffectParameterId::Drive:
		return tr("The level into the harmonic generator; raising it brings harmonics out of quieter passages.");
	case EffectParameterId::From:
		return tr("Harmonics are made from the sound above this frequency; 0 Hz means the whole signal.");
	case EffectParameterId::Width:
		return tr("100% leaves the stereo image as it is, 0% is mono, and more than 100% widens it.");
	case EffectParameterId::Above:
		return tr("Only the sound above this frequency changes; 0 Hz means the whole signal.");
	case EffectParameterId::Threshold:
		return tr("Sound louder than this is turned down.");
	case EffectParameterId::Ratio:
		return tr("How strongly loud sound is turned down: at 3 : 1, 12 dB over the threshold becomes 4 dB.");
	case EffectParameterId::Attack:
		return tr("How fast loud sound is turned down; 0 ms is at once.");
	case EffectParameterId::Release:
		return tr("How fast the level comes back after a loud sound; 0 ms is at once.");
	case EffectParameterId::Ceiling:
		return tr("No sample leaves this row louder than this.");
	}
	return QString();
}

void EffectCardEditor::commit()
{
	// Every edit writes a canonical line, so the engine's message is gone.
	validation->setVisible(!model.error().isEmpty());
	emit updateModel();
}

#include "FilterCardEditorRegistry.h"

namespace
{
// Every line of these commands opens the card, a refused one included: a
// refused line would otherwise fall back to raw text.
IFilterGUI* createEffectCard(FilterTable*, const QString& command, const QString& parameters)
{
	if (EffectCardModel(command, parameters).command() != command)
		return nullptr;
	return new EffectCardEditor(command, parameters);
}
}

REGISTER_FILTER_CARD_EDITOR(Contour, createEffectCard)
REGISTER_FILTER_CARD_EDITOR(BassShape, createEffectCard)
REGISTER_FILTER_CARD_EDITOR(TrebleLift, createEffectCard)
REGISTER_FILTER_CARD_EDITOR(Harmonics, createEffectCard)
REGISTER_FILTER_CARD_EDITOR(StereoWidth, createEffectCard)
REGISTER_FILTER_CARD_EDITOR(Compressor, createEffectCard)
REGISTER_FILTER_CARD_EDITOR(Limiter, createEffectCard)
