/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstParameterSheet.h"

#include <algorithm>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLocale>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QPalette>
#include <QPointer>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "BottomSheet.h"
#include "PhoneLayout.h"
#include "PhoneScroll.h"
#include "PhoneStyle.h"
#include "Editor/SkinManager.h"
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

// The plug-in's own text for the value with its unit after a no-break space
// ("-6.0 dB"), or empty when the host reports none. A unit the text already
// ends with is not repeated.
QString hostText(const VstParameterSource::Parameter& parameter)
{
	const QString display = parameter.display.trimmed();
	const QString unit = parameter.unit.trimmed();
	if (display.isEmpty() || unit.isEmpty() || display.endsWith(unit))
		return display;
	return display + QChar(0x00A0) + unit;
}

// The share of the line a long name keeps beside a long value; a shorter
// name keeps its whole width.
constexpr double NameShare = 0.4;

// One parameter: its name and value on a line, and under them a slider with
// a one-point step button at each end. A parameter the host refuses to set
// shows its name and value only, in the skin's muted text colour.
class ParameterRow : public QWidget
{
public:
	ParameterRow(VstParameterSource* source, const VstParameterSource::Parameter& parameter, QWidget* parent)
		: QWidget(parent), source(source), id(parameter.id), parameterName(parameter.name)
	{
		setObjectName(QStringLiteral("VstParameterRow"));
		setStyleSheet(QStringLiteral("#VstParameterRow { background: transparent; }"));
		column = new QVBoxLayout(this);
		column->setContentsMargins(0, 4, 0, 4);
		column->setSpacing(2);

		line = new QHBoxLayout();
		line->setContentsMargins(0, 0, 0, 0);
		line->setSpacing(16);
		nameLabel = new ElidedLabel(this);
		nameLabel->setObjectName(QStringLiteral("VstParameterName"));
		nameLabel->setElideMode(Qt::ElideRight);
		nameLabel->setFullText(parameter.name);
		nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		line->addWidget(nameLabel, 1);
		// The value takes its text's width up to a cap (resizeEvent), so a
		// long host text elides instead of pushing the name off the line.
		value = new ElidedLabel(this);
		value->setObjectName(QStringLiteral("VstParameterValue"));
		value->setElideMode(Qt::ElideRight);
		value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		value->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
		line->addWidget(value);
		column->addLayout(line);

		current = parameter.value;
		host = hostText(parameter);
		applyWritable(parameter.writable);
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

	// Readback from the worker. A slider under a finger keeps the finger's
	// position; the text still follows the host's own text when it sends
	// one, which trails the finger by the round trip.
	void readBack(const VstParameterSource::Parameter& parameter)
	{
		current = parameter.value;
		host = hostText(parameter);
		applyWritable(parameter.writable);
		if (slider != nullptr && slider->isSliderDown())
		{
			if (!host.isEmpty())
				setValueText(host);
		}
		else
			showValue(parameter.value);
	}

protected:
	void resizeEvent(QResizeEvent* event) override
	{
		QWidget::resizeEvent(event);
		capValue();
	}

private:
	// The controls exist only once the parameter is writable; a row whose
	// parameter stops being writable hides them. A writable row keeps the
	// skin's colours untouched.
	void applyWritable(bool writable)
	{
		if (writable && controls == nullptr)
			buildControls();
		if (controls != nullptr)
		{
			for (int index = 0; index < controls->count(); ++index)
			{
				if (QWidget* widget = controls->itemAt(index)->widget())
					widget->setVisible(writable);
			}
		}
		if (readOnly == !writable)
			return;
		readOnly = !writable;
		const QString muted = SkinManager::instance()->tokens().mutedText;
		for (QLabel* label : { static_cast<QLabel*>(nameLabel), static_cast<QLabel*>(value) })
		{
			// An empty palette inherits the parent's again.
			QPalette palette;
			if (readOnly)
			{
				palette = label->palette();
				palette.setColor(QPalette::WindowText, QColor(muted));
			}
			label->setPalette(palette);
		}
		// The skins' sheets colour every label; the row's own rule wins over
		// them for its labels.
		const QString rowRule = QStringLiteral("#VstParameterRow { background: transparent; }");
		setStyleSheet(readOnly ? rowRule + QStringLiteral(" QLabel { color: %1; }").arg(muted) : rowRule);
		const QString readOnlyNote = readOnly ? QCoreApplication::translate("VstParameterSheet", "Read-only") : QString();
		setAccessibleName(readOnly ? parameterName : QString());
		setAccessibleDescription(readOnlyNote);
		value->setAccessibleDescription(readOnlyNote);
	}

	void buildControls()
	{
		controls = new QHBoxLayout();
		controls->setContentsMargins(0, 0, 0, 0);
		controls->setSpacing(4);
		auto makeStep = [this](const QString& glyph, const QString& label, double delta) {
			auto* button = new QToolButton(this);
			button->setObjectName(QStringLiteral("VstParameterStep"));
			button->setText(glyph);
			button->setAccessibleName(label);
			button->setToolTip(label);
			PhoneStyle::holdSize(button, PhoneStyle::controlHeight(), PhoneStyle::controlHeight(), true, true);
			button->setAutoRepeat(true);
			connect(button, &QToolButton::clicked, this, [this, delta]() {
				step(delta);
			});
			return button;
		};
		controls->addWidget(makeStep(QStringLiteral("−"), QCoreApplication::translate("VstParameterSheet", "Decrease %1").arg(parameterName), -0.01));
		slider = new QSlider(Qt::Horizontal, this);
		slider->setObjectName(QStringLiteral("VstParameterSlider"));
		slider->setRange(0, SliderSteps);
		slider->setMinimumHeight(PhoneStyle::controlHeight());
		slider->setAccessibleName(parameterName);
		// The skins paint every plain widget with the window colour; the
		// slider's own area shows the sheet under its groove instead.
		slider->setStyleSheet(QStringLiteral("QSlider { background: transparent; }"));
		controls->addWidget(slider, 1);
		controls->addWidget(makeStep(QStringLiteral("+"), QCoreApplication::translate("VstParameterSheet", "Increase %1").arg(parameterName), 0.01));
		column->addLayout(controls);

		sendTimer.setSingleShot(true);
		connect(&sendTimer, &QTimer::timeout, this, [this]() { sendPending(); });
		connect(slider, &QSlider::sliderMoved, this, [this](int position) { dragged(position); });
		// A finger that rests on the handle drags it in any direction; the
		// sheet does not scroll away under it.
		connect(slider, &QSlider::sliderPressed, this, [this]() { PhoneScroll::claim(slider); });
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
	}

	// The host's text when it sends one, the percentage otherwise.
	QString valueText(double normalised) const
	{
		return host.isEmpty() ? percentText(normalised) : host;
	}

	void setValueText(const QString& text)
	{
		if (value->fullText() == text)
			return;
		// Tabular digits, so a number does not jitter while it changes. The
		// feature also widens spaces and punctuation, so a text without
		// digits ("Off", a room's name) keeps the font's own spacing.
		const bool digits = std::any_of(text.cbegin(), text.cend(), [](QChar character) { return character.isDigit(); });
		if (digits != tabular)
		{
			QFont font = value->font();
			if (digits)
				font.setFeature(QFont::Tag("tnum"), 1);
			else
				font.unsetFeature(QFont::Tag("tnum"));
			value->setFont(font);
			tabular = digits;
		}
		value->setFullText(text);
	}

	// The value's widest: the line less what the name keeps (its whole width
	// when short, NameShare of the line when long). Past it the value elides.
	void capValue()
	{
		const int width = contentsRect().width();
		if (width <= 0)
			return;
		const int nameKeeps = qMin(nameLabel->sizeHint().width(), int(width * NameShare));
		value->setMaximumWidth(qMax(value->minimumSizeHint().width(), width - line->spacing() - nameKeeps));
	}

	void showValue(double normalised)
	{
		if (slider != nullptr)
		{
			const QSignalBlocker blocker(slider);
			slider->setValue(qRound(qBound(0.0, normalised, 1.0) * SliderSteps));
		}
		setValueText(valueText(normalised));
	}

	void dragged(int position)
	{
		pending = position / double(SliderSteps);
		// Without host text the percentage follows the finger; host text
		// waits for the host's answer.
		if (host.isEmpty())
			setValueText(percentText(pending));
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
		if (host.isEmpty())
			setValueText(percentText(current));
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
	QVBoxLayout* column = nullptr;
	QHBoxLayout* line = nullptr;
	QHBoxLayout* controls = nullptr;
	ElidedLabel* nameLabel = nullptr;
	ElidedLabel* value = nullptr;
	QSlider* slider = nullptr;
	QTimer sendTimer;
	QElapsedTimer sinceSend;
	QString host;
	bool readOnly = false;
	bool tabular = false;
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
		sheet->addWidget(filter);
		PhoneStyle::holdControlHeight(filter);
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
		// The whole parameter comes back: the slider's position, the host's
		// text for the value and whether it can still be set.
		QHash<quint32, VstParameterSource::Parameter> current;
		for (const VstParameterSource::Parameter& parameter : watched->parameters())
			current.insert(parameter.id, parameter);
		for (ParameterRow* row : parameterRows(sheet))
		{
			const auto found = current.constFind(row->parameterId());
			if (found != current.constEnd())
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
