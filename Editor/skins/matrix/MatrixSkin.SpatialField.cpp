/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "MatrixSkin.h"

#include <QPainter>
#include <QPainterStateGuard>
#include <QtMath>

#include "MatrixSkinDetail.h"

// The SpatialObjects field as a board: the plan is cut into seven by seven
// cells with a letter rail above and a number rail on the left, so every
// position has a coordinate (the listener is D4). A cell with an object in
// it is a lit lamp; the object's height is a bar on the cell's top or
// bottom edge. Speakers are marks on the cell edge nearest their bearing
// and light with their bed. Lines are one pixel and unsmoothed, and the
// only colour is the lamp, which is a state.
void MatrixSkin::paintSpatialField(QPainter& painter, const SpatialFieldState& state, const SkinTokens& tokens) const
{
	constexpr int cells = 7;
	constexpr int rail = 14;
	const QColor ink(tokens.text);
	const QColor muted(tokens.mutedText);
	const QColor line(tokens.border);
	const QColor lamp(tokens.success);

	painter.setRenderHint(QPainter::Antialiasing, false);
	painter.fillRect(state.rect, QColor(tokens.surfaceSunken));

	QPainterStateGuard guard(&painter);
	if (!state.enabled)
		painter.setOpacity(0.4);

	const int pitch = qMin(state.rect.width() - rail - 2, state.rect.height() - rail - 2) / cells;
	const int board = pitch * cells;
	const QRect grid(state.rect.left() + rail + (state.rect.width() - rail - board) / 2,
		state.rect.top() + rail + (state.rect.height() - rail - board) / 2, board, board);

	// The rails.
	QFont mono(tokens.monoFontFamily);
	mono.setPointSizeF(8.0);
	painter.setFont(mono);
	painter.setRenderHint(QPainter::TextAntialiasing, true);
	painter.setPen(muted);
	for (int i = 0; i < cells; ++i)
	{
		painter.drawText(QRect(grid.left() + i * pitch, grid.top() - rail, pitch, rail), Qt::AlignCenter,
			QString(QChar(QLatin1Char('A').unicode() + i)));
		painter.drawText(QRect(grid.left() - rail, grid.top() + i * pitch, rail, pitch), Qt::AlignCenter,
			QString::number(i + 1));
	}

	// The cell lines.
	painter.setPen(line);
	for (int i = 0; i <= cells; ++i)
	{
		painter.drawLine(grid.left() + i * pitch, grid.top(), grid.left() + i * pitch, grid.bottom() + 1);
		painter.drawLine(grid.left(), grid.top() + i * pitch, grid.right() + 1, grid.top() + i * pitch);
	}

	auto cellOf = [&](const QPointF& plan) {
		// -1..1 onto 0..cells; the front is row 1.
		const int column = qBound(0, static_cast<int>((plan.x() + 1.0) / 2.0 * cells), cells - 1);
		const int row = qBound(0, static_cast<int>((1.0 - plan.y()) / 2.0 * cells), cells - 1);
		return QRect(grid.left() + column * pitch + 1, grid.top() + row * pitch + 1, pitch - 1, pitch - 1);
	};

	// The listener's cell carries a mark, not a lamp.
	const QRect centre = cellOf(QPointF(0, 0));
	painter.fillRect(QRect(centre.center().x() - 1, centre.center().y() - 1, 3, 3), muted);

	const bool lit = state.live && state.enabled;
	for (const SpatialFieldState::Speaker& speaker : state.speakers)
	{
		const bool sounding = lit && speaker.level > 0.05;
		const QColor mark = sounding ? (speaker.level > 0.5 ? ink : muted) : line;
		if (speaker.lfe)
		{
			painter.fillRect(QRect(grid.left() - 5, grid.bottom() - 3, 4, 4), mark);
			continue;
		}
		// Just inside the board's edge, clear of the rails, at the speaker's
		// bearing; a height speaker is
		// the taller mark.
		const qreal reach = board / 2.0 - 4.0;
		const qreal scale = 1.0 / qMax(qAbs(speaker.plan.x()), qAbs(speaker.plan.y()));
		const QPoint at(qRound(grid.center().x() + speaker.plan.x() * scale * reach),
			qRound(grid.center().y() - speaker.plan.y() * scale * reach));
		const int size = speaker.height > 0.1 ? 7 : 5;
		painter.fillRect(QRect(at.x() - size / 2, at.y() - size / 2, size, size), mark);
	}

	if (!lit)
		return;
	for (const SpatialFieldState::Object& object : state.objects)
	{
		const QRect cell = cellOf(object.plan);
		QColor fill = lamp;
		fill.setAlphaF(static_cast<float>(0.35 + 0.65 * object.level));
		painter.fillRect(cell.adjusted(2, 2, -2, -2), fill);
		if (object.height > 0.1)
			painter.fillRect(QRect(cell.left(), cell.top(), cell.width(), 2), lamp);
		else if (object.height < -0.1)
			painter.fillRect(QRect(cell.left(), cell.bottom() - 1, cell.width(), 2), lamp);
	}
}
