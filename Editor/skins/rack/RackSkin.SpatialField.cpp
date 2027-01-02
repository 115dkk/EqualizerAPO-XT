/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "RackSkin.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPainterStateGuard>
#include <QtMath>

#include "Editor/skins/rack/RackPalette.h"

// The SpatialObjects field as a round-sweep display set into the
// faceplate: a recessed glass well that is dark in both finishes (the
// display law), a graticule in unlit segment green, speakers as segments on
// the rim that light with their bed, and objects as blips. A blip is a lit
// square with a tail towards the centre, so a bearing reads at a glance;
// height is a bar above or below it. Switched off, every segment falls to
// its unlit tone: the display loses power, it does not fade.
void RackSkin::paintSpatialField(QPainter& painter, const SpatialFieldState& state, const SkinTokens& tokens) const
{
	const bool dark = tokens.dark;
	const QColor off = RackPalette::SegmentOff(dark);
	const QColor dim = RackPalette::SegmentDim(dark);
	const QColor bright = RackPalette::SegmentBright(dark);

	painter.setRenderHint(QPainter::Antialiasing, true);
	const QRectF frame = QRectF(state.rect).adjusted(0.5, 0.5, -0.5, -0.5);
	// The bezel and its lip, then the glass.
	QPainterPath bezel;
	bezel.addRoundedRect(frame, 4.0, 4.0);
	painter.fillPath(bezel, RackPalette::GlassBezel(dark));
	painter.setPen(QPen(RackPalette::GlassBezelLip(dark), 1.0));
	painter.setBrush(Qt::NoBrush);
	painter.drawPath(bezel);
	const QRectF glassRect = frame.adjusted(3, 3, -3, -3);
	QLinearGradient glass(glassRect.topLeft(), glassRect.bottomLeft());
	glass.setColorAt(0.0, RackPalette::GlassTop(dark));
	glass.setColorAt(1.0, RackPalette::GlassBottom(dark));
	QPainterPath well;
	well.addRoundedRect(glassRect, 2.0, 2.0);
	painter.fillPath(well, glass);

	const bool powered = state.enabled;
	const bool lit = powered && state.live;
	const QRectF square = spatialFieldSquare(glassRect.adjusted(11, 11, -11, -11));

	// The graticule: the rim, a half-range ring and the cross.
	QColor graticule = off;
	graticule.setAlphaF(static_cast<float>(powered ? 0.9 : 0.5));
	painter.setPen(QPen(graticule, 1.0));
	painter.drawEllipse(square);
	painter.drawEllipse(square.center(), square.width() / 4.0, square.width() / 4.0);
	painter.drawLine(QPointF(square.center().x(), square.top()), QPointF(square.center().x(), square.bottom()));
	painter.drawLine(QPointF(square.left(), square.center().y()), QPointF(square.right(), square.center().y()));

	// A height speaker sits outside the rim.
	const auto point = [&](const QPointF& plan, double height) {
		return spatialFieldPoint(square, plan, height > 0.1 ? -5.0 : 0.0);
	};
	for (const SpatialFieldState::Speaker& speaker : state.speakers)
	{
		QColor segment = off;
		if (lit && speaker.level > 0.5)
			segment = bright;
		else if (lit && speaker.level > 0.05)
			segment = dim;
		painter.setPen(Qt::NoPen);
		painter.setBrush(segment);
		if (speaker.lfe)
		{
			painter.drawRect(QRectF(square.left() - 2.0, square.bottom() - 3.0, 6.0, 4.0));
			continue;
		}
		const QPointF at = point(speaker.plan, speaker.height);
		QPainterStateGuard turn(&painter);
		painter.translate(at);
		painter.rotate(qRadiansToDegrees(std::atan2(speaker.plan.x(), speaker.plan.y())));
		painter.drawRect(QRectF(-4.0, -1.5, 8.0, 3.0));
	}

	if (!lit)
		return;
	for (const SpatialFieldState::Object& object : state.objects)
	{
		const QPointF at = point(object.plan, object.height);
		const QColor glow = object.level > 0.5 ? bright : dim;
		// The tail: a third of the way back to the centre.
		QColor tail = glow;
		tail.setAlphaF(static_cast<float>(0.45));
		painter.setPen(QPen(tail, 1.0));
		painter.drawLine(at, at + (square.center() - at) / 3.0);
		painter.setPen(Qt::NoPen);
		painter.setBrush(glow);
		const qreal half = 2.0 + 1.5 * object.level;
		painter.drawRect(QRectF(at.x() - half, at.y() - half, 2 * half, 2 * half));
		if (qAbs(object.height) > 0.1)
		{
			const qreal room = object.height > 0 ? at.y() - glassRect.top() : glassRect.bottom() - at.y();
			const qreal reach = qMin(2.0 + 5.0 * qAbs(object.height), room - half - 1.0);
			const qreal from = object.height > 0 ? at.y() - half - 1.0 - reach : at.y() + half + 1.0;
			painter.drawRect(QRectF(at.x() - 0.75, from, 1.5, reach));
		}
	}
}
