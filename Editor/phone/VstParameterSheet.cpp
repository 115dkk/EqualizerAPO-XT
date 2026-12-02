/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstParameterSheet.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLocale>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "BottomSheet.h"
#include "PhoneLayout.h"
#include "Editor/widgets/ElidedLabel.h"

namespace
{
// Slider steps per full range: a tenth of a percentage point, the precision
// the value is shown with.
constexpr int SliderSteps = 1000;
// At most about thirty values a second go to the worker while a finger drags.
constexpr int SendIntervalMs = 33;

QString percentText(double value)
{
	return QStringLiteral("%1 %").arg(QLocale().toString(value * 100.0, 'f', 1));
}

// One parameter: its name and value on a line, and under them a slider with
// a one-point step button at each end.
class ParameterRow : public QWidget
{
public:
	ParameterRow(VstParameterSource* source, const VstParameterSource::Parameter& parameter, QWidget* parent)
		: QWidget(parent), source(source), id(parameter.id), parameterName(parameter.name)
	{
		setObjectName(QStringLiteral("VstParameterRow"));
		setStyleSheet(QStringLiteral("#VstParameterRow { background: transparent; }"));
		auto* column = new QVBoxLayout(this);
		column->setContentsMargins(0, 4, 0, 4);
		column->setSpacing(2);

		auto* line = new QHBoxLayout();
		line->setContentsMargins(0, 0, 0, 0);
		auto* name = new ElidedLabel(this);
		name->setObjectName(QStringLiteral("VstParameterName"));
		name->setElideMode(Qt::ElideRight);
		name->setFullText(parameter.name);
		name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		line->addWidget(name, 1);
		value = new QLabel(this);
		value->setObjectName(QStringLiteral("VstParameterValue"));
		value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		// Tabular digits, so the value does not jitter while it changes.
		QFont figures = value->font();
		figures.setFeature(QFont::Tag("tnum"), 1);
		value->setFont(figures);
		line->addWidget(value);
		column->addLayout(line);

		auto* controls = new QHBoxLayout();
		controls->setContentsMargins(0, 0, 0, 0);
		controls->setSpacing(4);
		auto makeStep = [this](const QString& glyph, const QString& name, double delta) {
			auto* button = new QToolButton(this);
			button->setObjectName(QStringLiteral("VstParameterStep"));
			button->setText(glyph);
			button->setAccessibleName(name);
			button->setToolTip(name);
			button->setFixedSize(PhoneLayout::FieldHeight, PhoneLayout::FieldHeight);
			button->setAutoRepeat(true);
			connect(button, &QToolButton::clicked, this, [this, delta]() {
				step(delta);
			});
			return button;
		};
		controls->addWidget(makeStep(QStringLiteral("−"), QCoreApplication::translate("VstParameterSheet", "Decrease %1").arg(parameter.name), -0.01));
		slider = new QSlider(Qt::Horizontal, this);
		slider->setObjectName(QStringLiteral("VstParameterSlider"));
		slider->setRange(0, SliderSteps);
		slider->setMinimumHeight(PhoneLayout::FieldHeight);
		slider->setAccessibleName(parameter.name);
		// The skins paint every plain widget with the window colour; the
		// slider's own area shows the sheet under its groove instead.
		slider->setStyleSheet(QStringLiteral("QSlider { background: transparent; }"));
		controls->addWidget(slider, 1);
		controls->addWidget(makeStep(QStringLiteral("+"), QCoreApplication::translate("VstParameterSheet", "Increase %1").arg(parameter.name), 0.01));
		column->addLayout(controls);

		sendTimer.setSingleShot(true);
		connect(&sendTimer, &QTimer::timeout, this, [this]() { sendPending(); });
		connect(slider, &QSlider::sliderMoved, this, [this](int position) { dragged(position); });
		connect(slider, &QSlider::sliderReleased, this, [this]() {
			// The final position always goes, whatever the throttle held.
			sendTimer.stop();
			send(slider->value() / double(SliderSteps));
		});
		// A tap on the groove moves the slider without a drag.
		connect(slider, &QSlider::actionTriggered, this, [this](int action) {
			if (action != QAbstractSlider::SliderMove && !slider->isSliderDown())
				QTimer::singleShot(0, this, [this]() { send(slider->value() / double(SliderSteps)); });
		});
		showValue(parameter.value);
	}

	quint32 parameterId() const
	{
		return id;
	}

	const QString& name() const
	{
		return parameterName;
	}

	// Readback from the worker; a slider under a finger keeps the finger's
	// position.
	void readBack(double normalised)
	{
		current = normalised;
		if (!slider->isSliderDown())
			showValue(normalised);
	}

private:
	void showValue(double normalised)
	{
		const QSignalBlocker blocker(slider);
		slider->setValue(qRound(qBound(0.0, normalised, 1.0) * SliderSteps));
		value->setText(percentText(normalised));
	}

	void dragged(int position)
	{
		pending = position / double(SliderSteps);
		value->setText(percentText(pending));
		if (!sinceSend.isValid() || sinceSend.elapsed() >= SendIntervalMs)
			sendPending();
		else if (!sendTimer.isActive())
			sendTimer.start(SendIntervalMs - int(sinceSend.elapsed()));
	}

	void sendPending()
	{
		if (pending >= 0.0)
			send(pending);
	}

	void send(double normalised)
	{
		pending = -1.0;
		sinceSend.restart();
		current = qBound(0.0, normalised, 1.0);
		value->setText(percentText(current));
		if (source != nullptr)
			source->setParameter(id, current);
	}

	void step(double delta)
	{
		send(current + delta);
		showValue(current);
	}

	QPointer<VstParameterSource> source;
	quint32 id = 0;
	QString parameterName;
	QLabel* value = nullptr;
	QSlider* slider = nullptr;
	QTimer sendTimer;
	QElapsedTimer sinceSend;
	double pending = -1.0;
	double current = 0.0;
};

// The sheet's rows (ParameterRow has no Q_OBJECT, so findChildren cannot
// look it up by type).
QList<ParameterRow*> parameterRows(QWidget* sheet)
{
	QList<ParameterRow*> rows;
	for (QWidget* widget : sheet->findChildren<QWidget*>(QStringLiteral("VstParameterRow")))
	{
		if (auto* row = dynamic_cast<ParameterRow*>(widget))
			rows.append(row);
	}
	return rows;
}
}

bool vstParameterPanelAvailable()
{
	return PhoneLayout::active();
}

bool openVstParameterPanel(QWidget* parent, VstParameterSource* source)
{
	if (!vstParameterPanelAvailable() || parent == nullptr || source == nullptr || parent->window() == nullptr)
		return false;
	auto* sheet = new BottomSheet(parent->window());
	sheet->setObjectName(QStringLiteral("VstParameterSheet"));
	sheet->setTitle(source->title());
	const QPointer<VstParameterSource> watched(source);

	const QList<VstParameterSource::Parameter> parameters = source->parameters();
	// A long list gets a filter above it; it waits for a tap, so the keyboard
	// does not cover the list when the sheet opens.
	if (parameters.size() > 12)
	{
		auto* filter = new QLineEdit;
		filter->setObjectName(QStringLiteral("VstParameterFilter"));
		filter->setPlaceholderText(QCoreApplication::translate("VstParameterSheet", "Filter parameters"));
		filter->setClearButtonEnabled(true);
		filter->setFocusPolicy(Qt::ClickFocus);
		filter->setStyleSheet(QStringLiteral("QLineEdit { min-height: %1px; }").arg(PhoneLayout::FieldHeight));
		sheet->addWidget(filter);
		QObject::connect(filter, &QLineEdit::textChanged, sheet, [sheet](const QString& text) {
			for (ParameterRow* row : parameterRows(sheet))
				row->parentWidget()->setVisible(text.isEmpty() || row->name().contains(text, Qt::CaseInsensitive));
		});
	}
	for (const VstParameterSource::Parameter& parameter : parameters)
	{
		auto* row = new ParameterRow(source, parameter, nullptr);
		sheet->addWidget(row);
	}

	auto refreshBusy = [sheet, watched]() {
		sheet->setTitleHint(watched != nullptr && watched->busy()
			? QCoreApplication::translate("VstParameterSheet", "Working…") : QString());
	};
	refreshBusy();
	QObject::connect(source, &VstParameterSource::parametersChanged, sheet, [sheet, watched, refreshBusy]() {
		if (watched == nullptr)
			return;
		QHash<quint32, double> values;
		for (const VstParameterSource::Parameter& parameter : watched->parameters())
			values.insert(parameter.id, parameter.value);
		for (ParameterRow* row : parameterRows(sheet))
		{
			const auto found = values.constFind(row->parameterId());
			if (found != values.constEnd())
				row->readBack(found.value());
		}
		refreshBusy();
	});
	// busy() has no signal of its own; the hint follows it while the sheet
	// is open.
	auto* busyPoll = new QTimer(sheet);
	busyPoll->setInterval(500);
	QObject::connect(busyPoll, &QTimer::timeout, sheet, refreshBusy);
	busyPoll->start();
	QObject::connect(source, &VstParameterSource::closed, sheet, &BottomSheet::dismiss);
	sheet->open();
	return true;
}
