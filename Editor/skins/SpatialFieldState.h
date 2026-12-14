/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QList>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QtGlobal>

// What the SpatialObjects card's field shows, handed to
// ISkin::paintSpatialField: the listener seen from above, the speakers of
// the line's layout around them and the objects the engine is rendering
// right now. SpatialFieldView owns the data and the timer; the skin paints
// everything, each in its own instrument.
//
// Plan coordinates have the listener at the origin, x to the right and y to
// the front, and are already limited to the unit circle. Height runs from
// -1 (straight below) to 1 (straight above). Level is 0 for silence and 1
// for full scale, on a decibel scale, so a skin can use it as an amount of
// light or ink directly.
struct SpatialFieldState
{
	QRect rect;

	struct Speaker
	{
		QString name;
		QPointF plan;
		double height = 0.0;
		// The LFE has no direction; a skin places it apart from the ring.
		bool lfe = false;
		// How loud the bed object routed to this speaker is.
		double level = 0.0;
	};
	QList<Speaker> speakers;

	struct Object
	{
		QPointF plan;
		double height = 0.0;
		double level = 0.0;
		// 1-based, stable while the object lives; skins that number things
		// print it.
		int number = 0;
	};
	// Moving objects only. Bed objects light their speakers instead.
	QList<Object> objects;

	// Objects are arriving and the engine renders them.
	bool live = false;
	// The row is switched on.
	bool enabled = true;
};

// The square a skin maps the unit circle onto, centred in its inner area.
inline QRectF spatialFieldSquare(const QRectF& inner)
{
	const qreal side = qMin(inner.width(), inner.height());
	return QRectF(inner.center().x() - side / 2.0, inner.center().y() - side / 2.0, side, side);
}

// A plan position in that square: the front is up.
inline QPointF spatialFieldPoint(const QRectF& square, const QPointF& plan, qreal inset = 0.0)
{
	const qreal radius = square.width() / 2.0 - inset;
	return QPointF(square.center().x() + plan.x() * radius, square.center().y() - plan.y() * radius);
}
