/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneStyle.h"

#include <cmath>

#include <QComboBox>
#include <QFrame>
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QLayoutItem>
#include <QPainter>
#include <QPixmap>
#include <QToolButton>
#include <QVariant>
#include <QWidget>

#include "Editor/SkinManager.h"
#include "Editor/SkinTokens.h"
#include "Editor/helpers/GUIHelper.h"
#include "Editor/skins/ISkin.h"
#include "Editor/skins/SkinThemeData.h"
#include "Editor/widgets/ValueScrubBox.h"
#include "PhoneLayout.h"

namespace PhoneStyle
{
QString listSheet(const SkinTokens& tokens)
{
	// Later rules of equal weight win, and this sheet comes after the skin's,
	// so each selector repeats the skin's own spelling with the container in
	// front to outweigh it. The card header and the controls the card row
	// builds take their sizes from their own sheets (FilterCardRow,
	// holdControlHeight).
	static const char* const sheet =
		// The tab bar is hidden (the document sheet replaces it); its pane
		// keeps no rule under the app bar.
		"QTabWidget#MainTabWidget::pane { border: none; margin: 0px; padding: 0px; }"
		// A spin box's own line edit fills the box; the box carries the height.
		"QWidget#FilterCardBody QAbstractSpinBox > QLineEdit { min-height: 0px; }"
		// A line edit's clear button is a QToolButton, so the skins' tool
		// button rule gives it a desktop minimum height (34 px in Flat). Qt
		// centres it for 18 px; held taller than the one-line field, it hung
		// over the bottom edge.
		"QLineEdit > QToolButton { min-height: 0px; min-width: 0px; padding: 0px; margin: 0px; border: none; }";
	QString qss = QString::fromLatin1(sheet);
	return SkinThemeData::substituteTokens(qss, tokens);
}

namespace
{
// Whether the sheet draws widget at size as a pill: its corner radius, read
// off the rendered cap where its outline first crosses the diagonal from
// the top left corner, is at least half its height.
bool drawnAsPill(QWidget* widget, const QSize& size)
{
	if (size.height() <= 0)
		return false;
	widget->resize(size);
	// Rendered over nothing, at four times its size: what the sheet leaves
	// out at the corners stays transparent.
	constexpr int ratio = 4;
	QImage cap(size * ratio, QImage::Format_ARGB32_Premultiplied);
	cap.setDevicePixelRatio(ratio);
	cap.fill(Qt::transparent);
	widget->render(&cap, QPoint(), QRegion(), QWidget::DrawChildren);
	int step = 0;
	const int limit = qMin(cap.width(), cap.height());
	while (step < limit && qAlpha(cap.pixel(step, step)) < 128)
		++step;
	// A circle of radius r crosses the diagonal r (1 - 1/sqrt 2) in from the
	// corner.
	const qreal radius = (step / qreal(ratio)) / (1.0 - 1.0 / std::sqrt(2.0));
	return radius >= size.height() / 2.0 - 1.0;
}
}

const PhoneControlMetrics& controlMetrics()
{
	static PhoneControlMetrics metrics;
	static QString key;
	SkinManager* skins = SkinManager::instance();
	const QString current = skins->isHeritage() ? QStringLiteral("heritage")
		: skins->currentSkinId() + (skins->isDark() ? QStringLiteral("/dark") : QStringLiteral("/light"));
	if (current == key)
		return metrics;
	key = current;
	if (skins->isHeritage())
	{
		metrics = PhoneControlMetrics();
		metrics.slim = false;
		return metrics;
	}
	// Stand-ins under the object names and properties of a card, so the
	// skin's sheet sets their fonts and sizes as it does on a card.
	QFrame card;
	card.setObjectName(QStringLiteral("FilterCardRow"));
	QWidget* header = new QWidget(&card);
	header->setObjectName(QStringLiteral("FilterCardHeader"));
	QWidget* body = new QWidget(&card);
	body->setObjectName(QStringLiteral("FilterCardBody"));
	auto* field = new ValueScrubBox(body);
	auto* value = new QLabel(body);
	value->setObjectName(QStringLiteral("EditableValue"));
	auto* combo = new QComboBox(body);
	auto* power = new QToolButton(header);
	power->setObjectName(QStringLiteral("FilterCardIconButton"));
	power->setProperty("powerToggle", true);
	power->setCheckable(true);
	power->setChecked(true);
	QIcon powerIcon = skins->powerToggleIcon(true);
	if (powerIcon.isNull())
		powerIcon = QIcon(QStringLiteral(":/icons/power_on.svg"));
	power->setIcon(powerIcon);
	card.ensurePolished();
	PhoneControlProbe probe;
	for (QWidget* text : { body, static_cast<QWidget*>(field), static_cast<QWidget*>(value), static_cast<QWidget*>(combo) })
	{
		text->ensurePolished();
		probe.textHeight = qMax(probe.textHeight, text->fontMetrics().height());
	}
	// The size a layout gives the switch: its hint within the least and
	// greatest sizes the sheet sets.
	const QSize powerSize = QWidgetItem(power).sizeHint();
	probe.powerWidth = powerSize.width();
	probe.powerHeight = powerSize.height();
	probe.powerPill = drawnAsPill(power, powerSize);
	metrics = skins->phoneControlMetrics(probe);
	return metrics;
}

int controlHeight()
{
	return controlMetrics().control;
}

void holdSize(QWidget* widget, int height, int width, bool square, bool exact, const QString& extra)
{
	if (widget == nullptr)
		return;
	// The rule is keyed on a property of the widget itself, so it does not
	// reach the widget's children (a spin box's line edit), and the widget's
	// own sheet outranks every skin rule.
	static const QString marker = QStringLiteral("/* phone size */");
	QString base = widget->styleSheet();
	const qsizetype at = base.indexOf(marker);
	if (at >= 0)
		base.truncate(at);
	// A sheet of bare declarations cannot take a rule after it; it becomes the
	// rule it always meant (the widget and its children).
	if (!base.trimmed().isEmpty() && !base.contains(QLatin1Char('{')))
		base = QStringLiteral("* { %1 } ").arg(base);
	widget->setProperty("phoneSized", true);
	const QString selector = QStringLiteral("*[phoneSized=\"true\"]");
	if (!exact)
	{
		const QString widthRule = width > 0 ? QStringLiteral("min-width: %1px;").arg(width) : QString();
		widget->setStyleSheet(base + marker + QStringLiteral(" %1 { min-height: %2px; max-height: 1000px; %3 %4 }")
			.arg(selector).arg(height).arg(widthRule, extra));
		return;
	}
	// The style sheet sizes a widget's contents; its padding, border and
	// margin come on top. They are read off a polish with no content height.
	const QString widthRule = width > 0 ? QStringLiteral("min-width: 0px;") : QString();
	widget->setStyleSheet(base + marker + QStringLiteral(" %1 { min-height: 0px; max-height: 1000px; %2 %3 }")
		.arg(selector, widthRule, extra));
	widget->ensurePolished();
	const int frameHeight = widget->minimumHeight();
	const int frameWidth = width > 0 ? widget->minimumWidth() : 0;
	const int content = qMax(0, height - frameHeight);
	QString sizeRule = QStringLiteral("min-height: %1px; max-height: %1px;").arg(content);
	if (width > 0)
	{
		const int contentWidth = qMax(0, width - frameWidth);
		sizeRule += square ? QStringLiteral(" min-width: %1px; max-width: %1px;").arg(contentWidth)
			: QStringLiteral(" min-width: %1px;").arg(contentWidth);
	}
	widget->setStyleSheet(base + marker + QStringLiteral(" %1 { %2 %3 }").arg(selector, sizeRule, extra));
}

void holdChip(QWidget* chip)
{
	if (PhoneLayout::active() && controlMetrics().slim)
		holdControlHeight(chip);
}

int controlHeight(const QWidget* widget)
{
	const PhoneControlMetrics& metrics = controlMetrics();
	if (widget == nullptr || !metrics.slim)
		return metrics.control;
	// A control set in a taller face than the body's still shows its line
	// whole: its line height, 1 px of padding and 1 px of border above and
	// below.
	return qMax(metrics.control, widget->fontMetrics().height() + 4);
}

void holdControlHeight(QWidget* widget, int minimumWidth)
{
	if (widget == nullptr)
		return;
	const PhoneControlMetrics& metrics = controlMetrics();
	if (!metrics.slim)
	{
		holdSize(widget, metrics.control, minimumWidth, false, false);
		return;
	}
	// The line keeps 1 px of padding above and below, whatever the skin's
	// sheet gives the control on the desktop.
	widget->ensurePolished();
	holdSize(widget, controlHeight(widget), minimumWidth, false, true,
		QStringLiteral("padding-top: 1px; padding-bottom: 1px;"));
}

QColor strongBorder(const SkinTokens& tokens)
{
	const QColor strong(tokens.borderStrong);
	if (strong.isValid())
		return strong;
	// Halfway between the hairline and the muted ink: a control's outline
	// must show on the surface, where the hairline alone is meant to recede.
	const QColor border(tokens.border);
	const QColor muted(tokens.mutedText);
	return QColor((border.red() + muted.red()) / 2, (border.green() + muted.green()) / 2,
		(border.blue() + muted.blue()) / 2);
}

QColor onAccent(const SkinTokens& tokens)
{
	const QColor given(tokens.onAccent);
	if (given.isValid())
		return given;
	const QColor accent(tokens.accent);
	const double luminance = 0.2126 * accent.redF() + 0.7152 * accent.greenF() + 0.0722 * accent.blueF();
	return luminance > 0.55 ? QColor(QStringLiteral("#0f1216")) : QColor(Qt::white);
}

qreal controlRadius(const SkinTokens& tokens, qreal height)
{
	if (tokens.borderRadius <= 0)
		return 0;
	if (tokens.borderRadius >= 8)
		return height / 2;
	return tokens.borderRadius;
}

QIcon overflowIcon(const QColor& color, int size)
{
	QIcon result;
	for (const qreal scale : { 1.0, 2.0, 3.0 })
	{
		for (const QIcon::Mode mode : { QIcon::Normal, QIcon::Disabled })
		{
			QPixmap pixmap(qRound(size * scale), qRound(size * scale));
			pixmap.setDevicePixelRatio(scale);
			pixmap.fill(Qt::transparent);
			QPainter painter(&pixmap);
			painter.setRenderHint(QPainter::Antialiasing);
			QColor ink = color;
			if (mode == QIcon::Disabled)
				ink.setAlphaF(ink.alphaF() * 0.35);
			painter.setPen(Qt::NoPen);
			painter.setBrush(ink);
			const qreal dot = size / 9.0;
			for (int i = -1; i <= 1; ++i)
				painter.drawEllipse(QPointF(size / 2.0, size / 2.0 + i * size * 0.28), dot, dot);
			painter.end();
			result.addPixmap(pixmap, mode);
		}
	}
	return result;
}

QIcon icon(const QString& resource, const QColor& color, int size)
{
	return GUIHelper::tintedIcon(resource, color, size);
}
}
