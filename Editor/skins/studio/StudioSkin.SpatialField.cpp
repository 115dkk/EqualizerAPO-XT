/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "StudioSkin.h"

#include <QPainter>
#include <QPainterPath>
#include <QPainterStateGuard>
#include <QtMath>

#include "Editor/skins/shared/SkinPaint.h"

// The SpatialObjects field behind glass: an alpha pane with the reflection
// on its top edge, the listening circle as a faint arc, speakers as short
// radial ticks on it, and objects as points of light. Emphasis is the
// amount of light, never another colour: a louder object glows wider, and
// a switched-off row has its lights out. The glow is layered strokes.
void StudioSkin::paintSpatialField(QPainter& painter, const SpatialFieldState& state, const SkinTokens& tokens) const
{
	const bool dark = skinIsDark(tokens);
	const QColor accent(tokens.accent);
	const QColor muted(tokens.mutedText);

	painter.setRenderHint(QPainter::Antialiasing, true);
	const QRectF frame = QRectF(state.rect).adjusted(0.5, 0.5, -0.5, -0.5);
	QPainterPath pane;
	pane.addRoundedRect(frame, 8.0, 8.0);
	QColor glass(tokens.surfaceSunken);
	glass.setAlphaF(static_cast<float>(dark ? 0.72 : 0.9));
	painter.fillPath(pane, glass);
	QColor edge(tokens.border);
	painter.setPen(QPen(edge, 1.0));
	painter.setBrush(Qt::NoBrush);
	painter.drawPath(pane);
	if (state.enabled)
	{
		// The reflection: a lit line just inside the top edge.
		QColor shine(dark ? Qt::white : Qt::black);
		shine.setAlphaF(static_cast<float>(dark ? 0.16 : 0.08));
		painter.setPen(QPen(shine, 1.0));
		painter.drawLine(QPointF(frame.left() + 8.0, frame.top() + 1.0), QPointF(frame.right() - 8.0, frame.top() + 1.0));
	}

	const QRectF square = spatialFieldSquare(frame.adjusted(14, 14, -14, -14));
	QColor ring = muted;
	ring.setAlphaF(static_cast<float>(0.45));
	painter.setPen(QPen(ring, 1.0));
	painter.drawEllipse(square);
	QColor listener = muted;
	listener.setAlphaF(static_cast<float>(0.8));
	painter.setPen(Qt::NoPen);
	painter.setBrush(listener);
	painter.drawEllipse(square.center(), 2.5, 2.5);

	const bool lit = state.live && state.enabled;
	for (const SpatialFieldState::Speaker& speaker : state.speakers)
	{
		if (speaker.lfe)
		{
			QColor dot = lit && speaker.level > 0.0 ? accent : muted;
			dot.setAlphaF(static_cast<float>(lit ? 0.35 + 0.65 * speaker.level : 0.5));
			painter.setBrush(dot);
			painter.setPen(Qt::NoPen);
			painter.drawEllipse(QPointF(square.left() + 2.0, square.bottom() - 2.0), 2.5, 2.5);
			continue;
		}
		// A tick across the ring, longer for a height speaker.
		const qreal reach = speaker.height > 0.1 ? 7.0 : 4.0;
		const QPointF outer = spatialFieldPoint(square, speaker.plan, -reach / 2.0);
		const QPointF inner = spatialFieldPoint(square, speaker.plan, reach);
		QColor tick = lit && speaker.level > 0.0 ? accent : muted;
		tick.setAlphaF(static_cast<float>(lit ? 0.35 + 0.65 * speaker.level : 0.55));
		painter.setPen(QPen(tick, 2.0, Qt::SolidLine, Qt::RoundCap));
		painter.drawLine(outer, inner);
	}

	if (!lit)
		return;
	for (const SpatialFieldState::Object& object : state.objects)
	{
		const QPointF at = spatialFieldPoint(square, object.plan, 8.0);
		// Three strokes of falling alpha stand in for the glow.
		for (int layer = 3; layer >= 1; --layer)
		{
			QColor halo = accent;
			halo.setAlphaF(static_cast<float>((0.05 + 0.10 * object.level) * (4 - layer)));
			painter.setPen(Qt::NoPen);
			painter.setBrush(halo);
			const qreal radius = 2.5 + layer * (1.5 + 2.0 * object.level);
			painter.drawEllipse(at, radius, radius);
		}
		painter.setBrush(dark ? QColor(Qt::white) : accent);
		painter.drawEllipse(at, 2.0, 2.0);
		if (qAbs(object.height) > 0.1)
		{
			// Height lifts a small arc off the point, above it or below.
			QColor arc = accent;
			arc.setAlphaF(static_cast<float>(0.8));
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(arc, 1.5, Qt::SolidLine, Qt::RoundCap));
			const qreal lift = 7.0 + 5.0 * qAbs(object.height);
			const QRectF arcRect(at.x() - lift, at.y() - lift, 2 * lift, 2 * lift);
			painter.drawArc(arcRect, (object.height > 0 ? 60 : 240) * 16, 60 * 16);
		}
	}
}
