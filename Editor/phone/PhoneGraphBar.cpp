/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneGraphBar.h"

#include <QPainter>

#include "Editor/SkinManager.h"
#include "PhoneLayout.h"

PhoneGraphBar::PhoneGraphBar(QWidget* parent)
	: QAbstractButton(parent)
{
	setObjectName(QStringLiteral("PhoneGraphBar"));
	setFocusPolicy(Qt::TabFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) { update(); });
}

void PhoneGraphBar::setExpanded(bool value)
{
	expanded = value;
	update();
}

void PhoneGraphBar::setTexts(const QString& title, const QString& peakCaption)
{
	setText(title);
	setAccessibleName(title);
	caption = peakCaption;
	update();
}

void PhoneGraphBar::setPeak(const QString& value, const QString& level)
{
	if (peak == value && severity == level)
		return;
	peak = value;
	severity = level;
	update();
}

QSize PhoneGraphBar::sizeHint() const
{
	return QSize(0, PhoneLayout::GraphBarHeight);
}

QSize PhoneGraphBar::minimumSizeHint() const
{
	return sizeHint();
}

void PhoneGraphBar::paintEvent(QPaintEvent*)
{
	const SkinTokens& tokens = SkinManager::instance()->tokens();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.fillRect(rect(), QColor(isDown() ? tokens.cardHover : tokens.surface));
	painter.fillRect(QRect(0, 0, width(), 1), QColor(tokens.border));

	QFont bold = font();
	bold.setWeight(QFont::DemiBold);
	painter.setFont(bold);
	painter.setPen(QColor(tokens.text));
	const QRect titleRect(16, 0, width() / 2, height());
	painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, text());

	// The chevron points where the panel goes on a tap.
	const QPointF centre(width() - 24, height() / 2.0);
	QPen pen(QColor(tokens.mutedText), 1.8);
	pen.setCapStyle(Qt::RoundCap);
	pen.setJoinStyle(Qt::RoundJoin);
	painter.setPen(pen);
	const qreal lift = expanded ? 3 : -3;
	painter.drawPolyline(QPolygonF({ centre + QPointF(-6, -lift), centre + QPointF(0, lift),
		centre + QPointF(6, -lift) }));

	if (!peak.isEmpty())
	{
		QColor ink(tokens.text);
		if (severity == QLatin1String("warning"))
			ink = QColor(tokens.warning);
		else if (severity == QLatin1String("danger"))
			ink = QColor(tokens.danger);
		QFont valueFont = font();
		valueFont.setFamily(tokens.monoFontFamily);
		const QFontMetrics valueMetrics(valueFont);
		const int valueWidth = valueMetrics.horizontalAdvance(peak);
		const int right = width() - 48;
		painter.setFont(valueFont);
		painter.setPen(ink);
		painter.drawText(QRect(right - valueWidth, 0, valueWidth, height()), Qt::AlignRight | Qt::AlignVCenter, peak);
		QFont captionFont = font();
		captionFont.setPointSizeF(qMax(8.0, captionFont.pointSizeF() - 1.0));
		painter.setFont(captionFont);
		painter.setPen(QColor(tokens.mutedText));
		const int captionWidth = QFontMetrics(captionFont).horizontalAdvance(caption);
		painter.drawText(QRect(right - valueWidth - 8 - captionWidth, 0, captionWidth, height()),
			Qt::AlignRight | Qt::AlignVCenter, caption);
	}
}
