/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "MinimalSkin.h"

#include <QPainter>
#include <QPainterStateGuard>
#include <QtMath>

// The SpatialObjects field as a plotted table: hairlines and right angles
// only. The plan is a square with a centre cross, speakers are small
// squares on their bearings, and each object is a filled square with its
// number set beside it in the mono face, followed by + above ear level and
// - below. State rides the brightness ladder; no colour is added.
void MinimalSkin::paintSpatialField(QPainter& painter, const SpatialFieldState& state, const SkinTokens& tokens) const
{
	const QColor ink(tokens.text);
	const QColor muted(tokens.mutedText);
	const QColor line(tokens.border);

	painter.setRenderHint(QPainter::Antialiasing, false);
	const QRect frame = state.rect.adjusted(0, 0, -1, -1);
	painter.setPen(line);
	painter.setBrush(QColor(tokens.surface));
	painter.drawRect(frame);

	QPainterStateGuard guard(&painter);
	if (!state.enabled)
		painter.setOpacity(0.4);

	const QRectF square = spatialFieldSquare(QRectF(frame).adjusted(12, 12, -12, -12));
	const QPoint centre = square.center().toPoint();
	// The centre cross and four edge ticks: enough to read a bearing.
	painter.setPen(line);
	painter.drawLine(centre.x() - 6, centre.y(), centre.x() + 6, centre.y());
	painter.drawLine(centre.x(), centre.y() - 6, centre.x(), centre.y() + 6);
	const int left = qRound(square.left()), right = qRound(square.right());
	const int top = qRound(square.top()), bottom = qRound(square.bottom());
	painter.drawLine(centre.x(), top, centre.x(), top + 4);
	painter.drawLine(centre.x(), bottom - 4, centre.x(), bottom);
	painter.drawLine(left, centre.y(), left + 4, centre.y());
	painter.drawLine(right - 4, centre.y(), right, centre.y());

	for (const SpatialFieldState::Speaker& speaker : state.speakers)
	{
		const QPoint at = (speaker.lfe ? QPointF(square.left(), square.bottom())
			: spatialFieldPoint(square, speaker.plan)).toPoint();
		const QRect box(at.x() - 2, at.y() - 2, 5, 5);
		// Three steps of the ladder: silent, sounding, loud.
		const bool sounding = state.live && speaker.level > 0.05;
		painter.setPen(sounding ? ink : muted);
		painter.setBrush(sounding && speaker.level > 0.5 ? ink : QColor(tokens.surface));
		painter.drawRect(box);
	}

	if (!state.live)
		return;
	QFont mono(tokens.monoFontFamily);
	mono.setPointSizeF(8.0);
	painter.setFont(mono);
	painter.setRenderHint(QPainter::TextAntialiasing, true);
	for (const SpatialFieldState::Object& object : state.objects)
	{
		const QPoint at = spatialFieldPoint(square, object.plan, 6.0).toPoint();
		const int half = object.level > 0.5 ? 3 : 2;
		painter.fillRect(QRect(at.x() - half, at.y() - half, 2 * half + 1, 2 * half + 1), ink);
		QString label = QString::number(object.number);
		if (object.height > 0.1)
			label += QLatin1Char('+');
		else if (object.height < -0.1)
			label += QLatin1Char('-');
		painter.setPen(muted);
		// The label stands on the side that has room.
		const bool rightSide = at.x() < centre.x() + square.width() / 4;
		const QRect labelRect = rightSide ? QRect(at.x() + 6, at.y() - 7, 28, 14) : QRect(at.x() - 34, at.y() - 7, 28, 14);
		painter.drawText(labelRect, (rightSide ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter, label);
	}
}
