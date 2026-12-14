/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "FlatSkin.h"

#include <QPainter>
#include <QPainterPath>
#include <QPainterStateGuard>

#include "FlatPaint.h"

// The SpatialObjects field as the scatter chart of an ordinary desktop app:
// a card-coloured panel with one line around it, the listening circle in
// the same line, the speakers as small open rings that fill with their bed,
// and the objects as dots in the text ink. The accent stays out of it: it
// marks what the user picked, and nothing here is picked.
void FlatSkin::paintSpatialField(QPainter& painter, const SpatialFieldState& state, const SkinTokens& tokens) const
{
	const QColor ink(tokens.text);
	const QColor muted(tokens.mutedText);
	const QColor line(tokens.border);

	painter.setRenderHint(QPainter::Antialiasing, true);
	const QRectF frame(state.rect);
	FlatPaint::box(painter, frame, QColor(tokens.card), line, FlatPaint::surfaceRadius, 1.0);

	QPainterStateGuard guard(&painter);
	if (!state.enabled)
		painter.setOpacity(FlatPaint::disabledOpacity);

	const QRectF square = spatialFieldSquare(frame.adjusted(14, 14, -14, -14));
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(line, 1.0));
	painter.drawEllipse(square);
	// The front, so the plan has an up.
	painter.drawLine(QPointF(square.center().x(), square.top() - 5.0), QPointF(square.center().x(), square.top() + 5.0));

	painter.setPen(Qt::NoPen);
	painter.setBrush(muted);
	painter.drawEllipse(square.center(), 3.0, 3.0);

	for (const SpatialFieldState::Speaker& speaker : state.speakers)
	{
		const QPointF at = speaker.lfe ? QPointF(square.left() + 2.0, square.bottom() - 2.0)
			: spatialFieldPoint(square, speaker.plan);
		QColor fill = ink;
		fill.setAlphaF(static_cast<float>(state.live ? speaker.level : 0.0));
		// A height speaker is the smaller ring: it stands further away.
		const qreal radius = speaker.height > 0.1 ? 3.0 : 4.0;
		painter.setPen(QPen(muted, 1.0));
		painter.setBrush(QColor(tokens.card));
		painter.drawEllipse(at, radius, radius);
		painter.setPen(Qt::NoPen);
		painter.setBrush(fill);
		painter.drawEllipse(at, radius - 1.0, radius - 1.0);
	}

	if (!state.live)
		return;
	for (const SpatialFieldState::Object& object : state.objects)
	{
		const QPointF at = spatialFieldPoint(square, object.plan, 6.0);
		const qreal radius = 3.0 + 3.0 * object.level;
		if (qAbs(object.height) > 0.1)
		{
			// Height is a ring around the dot, wider the further from ear
			// level; below is dashed.
			const qreal ring = radius + 2.0 + 4.0 * qAbs(object.height);
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(muted, 1.0, object.height > 0 ? Qt::SolidLine : Qt::DashLine));
			painter.drawEllipse(at, ring, ring);
		}
		painter.setPen(Qt::NoPen);
		painter.setBrush(ink);
		painter.drawEllipse(at, radius, radius);
	}
}
