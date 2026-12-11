/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Stock Flat benchmark: an ordinary results page. Constitution:
	docs/skins/flat.md.

	- The subject is two lines of text: the file and the device, then the
	  facts in the quiet ink.
	- The chart is a panel (card surface, one line, 10px) with a hairline
	  grid and one line in the emphasis colour. The limit is a line one step
	  heavier than the grid with its label on it. Blocks over the limit are
	  drawn in the failure colour, one pixel heavier, with a pale fill down
	  to the limit: weight and fill are for those who cannot tell the two
	  colours apart.
	- The numbers are one panel divided by lines: caption, number, one quiet
	  line under it. A number that is itself the problem gets one dot before
	  its line, and the line turns to the body ink (rule 4).
*/

#include "BenchSkinPainter.h"

#include <cmath>

#include "Editor/skins/flat/FlatPaint.h"
#include "Editor/skins/shared/SkinPaint.h"

namespace
{
// A small rounded speaker with one sound arc, as in the device list.
void drawSpeakerGlyph(QPainter& painter, const QPointF& c, qreal s, const QColor& ink)
{
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	painter.setBrush(Qt::NoBrush);
	QPainterPath body;
	body.moveTo(c.x() - s * 0.50, c.y() - s * 0.22);
	body.lineTo(c.x() - s * 0.18, c.y() - s * 0.22);
	body.lineTo(c.x() + s * 0.12, c.y() - s * 0.50);
	body.lineTo(c.x() + s * 0.12, c.y() + s * 0.50);
	body.lineTo(c.x() - s * 0.18, c.y() + s * 0.22);
	body.lineTo(c.x() - s * 0.50, c.y() + s * 0.22);
	body.closeSubpath();
	painter.drawPath(body);
	painter.drawArc(QRectF(c.x() - s * 0.02, c.y() - s * 0.30, s * 0.52, s * 0.60), -55 * 16, 110 * 16);
	painter.restore();
}

class FlatBenchSkin : public BenchSkinPainter
{
public:
	int subjectHeight(const QFont&) const override
	{
		return 46;
	}

	int subjectWidth(const BenchSubject& s, const QFont&, const SkinTokens& t) const override
	{
		const QFontMetrics lead(FlatPaint::bodyFont(t, 15, QFont::DemiBold));
		const QFontMetrics body(FlatPaint::bodyFont(t, 14));
		const QFontMetrics quiet(FlatPaint::bodyFont(t, 13));
		const int first = lead.horizontalAdvance(s.config) + 22 + 22 + body.horizontalAdvance(s.connection) + 8
			+ quiet.horizontalAdvance(s.device);
		return qMax(first, quiet.horizontalAdvance(s.facts)) + 2;
	}

	void paintSubject(QPainter& painter, const QRect& rect, const BenchSubject& s, const QFont&, const SkinTokens& t) const override
	{
		painter.save();
		const QFont leadFont = FlatPaint::bodyFont(t, 15, QFont::DemiBold);
		const QFont bodyFont = FlatPaint::bodyFont(t, 14);
		const QFont quietFont = FlatPaint::numberFont(t, 13);
		const QFontMetrics lead(leadFont);
		const QFontMetrics body(bodyFont);
		const QRect first(rect.left(), rect.top() + 2, rect.width(), 22);

		painter.setFont(leadFont);
		painter.setPen(QColor(t.text));
		painter.drawText(first, Qt::AlignLeft | Qt::AlignVCenter, s.config);
		int x = rect.left() + lead.horizontalAdvance(s.config) + 22;
		drawSpeakerGlyph(painter, QPointF(x + 7.0, first.center().y() + 0.5), 14.0, QColor(t.mutedText));
		x += 22;
		painter.setFont(bodyFont);
		painter.drawText(QRect(x, first.top(), rect.right() - x, first.height()), Qt::AlignLeft | Qt::AlignVCenter, s.connection);
		x += body.horizontalAdvance(s.connection) + 8;
		painter.setFont(FlatPaint::bodyFont(t, 13));
		painter.setPen(QColor(t.mutedText));
		painter.drawText(QRect(x, first.top(), rect.right() - x, first.height()), Qt::AlignLeft | Qt::AlignVCenter, s.device);

		painter.setFont(quietFont);
		painter.drawText(QRect(rect.left(), rect.top() + 25, rect.width(), 19), Qt::AlignLeft | Qt::AlignVCenter, s.facts);
		painter.restore();
	}

	int chartHeight() const override
	{
		return 250;
	}

	void paintChart(QPainter& painter, const QRect& rect, const BenchChartState& state, const QFont&, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		FlatPaint::box(painter, QRectF(rect), QColor(t.card), QColor(t.border), FlatPaint::surfaceRadius);

		const QFont captionFont = FlatPaint::bodyFont(t, 13);
		const QFont axisFont = FlatPaint::numberFont(t, 12);
		const QFontMetrics axisFm(axisFont);
		const QColor muted(t.mutedText);

		painter.setFont(captionFont);
		painter.setPen(muted);
		painter.drawText(QRect(rect.left() + 16, rect.top() + 10, rect.width() - 32, 18), Qt::AlignLeft | Qt::AlignVCenter,
			state.caption + QStringLiteral(" (") + state.unitLabel + QStringLiteral(")"));

		const BenchPlot plot = plotFor(QRectF(rect).adjusted(46.0, 40.0, -18.0, -32.0), state);
		const double step = chartStepMs(plot.topMs);

		// Grid: horizontal hairlines with their numbers; the zero line one
		// step heavier.
		painter.setRenderHint(QPainter::Antialiasing, false);
		painter.setFont(axisFont);
		for (double ms = 0.0; ms <= plot.topMs + 0.001; ms += step)
		{
			const int y = int(std::lround(plot.yOfMs(ms)));
			painter.setPen(QPen(QColor(ms == 0.0 ? t.borderStrong : t.border), 1));
			painter.drawLine(int(plot.plot.left()), y, int(plot.plot.right()), y);
			painter.setPen(muted);
			painter.drawText(QRect(rect.left() + 8, y - 9, 30, 18), Qt::AlignRight | Qt::AlignVCenter, axisNumber(ms));
		}
		for (double second = 0.0; second <= plot.seconds + 0.001; second += 10.0)
		{
			const int x = int(std::lround(plot.xOfSecond(second)));
			painter.setPen(muted);
			const QString label = axisNumber(second) + QStringLiteral(" ") + state.secondsLabel;
			const int width = axisFm.horizontalAdvance(label);
			const int left = qBound(int(plot.plot.left()), x - width / 2, int(plot.plot.right()) - width);
			painter.drawText(QRect(left, int(plot.plot.bottom()) + 7, width + 2, 16), Qt::AlignLeft | Qt::AlignVCenter, label);
		}

		// The limit: the line a block may not cross, with its label on it.
		const int limitY = int(std::lround(plot.yOfMs(state.budgetMs)));
		painter.setPen(QPen(QColor(t.controlEdge), 1));
		painter.drawLine(int(plot.plot.left()), limitY, int(plot.plot.right()), limitY);
		const int labelWidth = axisFm.horizontalAdvance(state.limitLabel) + 12;
		const QRect labelRect(int(plot.plot.right()) - labelWidth, limitY - 19, labelWidth, 17);
		painter.setPen(QColor(t.text));
		painter.drawText(labelRect, Qt::AlignRight | Qt::AlignVCenter, state.limitLabel);
		painter.setRenderHint(QPainter::Antialiasing, true);

		const QPolygonF points = tracePoints(plot, state);
		if (points.size() < 2)
		{
			painter.restore();
			return;
		}

		// Over the limit: the pale fill from the line down to the limit.
		const QColor danger(t.danger);
		painter.save();
		painter.setClipRect(QRectF(plot.plot.left(), plot.plot.top(), plot.plot.width(), limitY - plot.plot.top()));
		QPainterPath area;
		area.moveTo(points.first().x(), limitY);
		for (const QPointF& point : points)
			area.lineTo(point);
		area.lineTo(points.last().x(), limitY);
		area.closeSubpath();
		painter.fillPath(area, withAlphaF(danger, 0.14));
		painter.restore();

		// The line: emphasis colour under the limit, failure colour and one
		// pixel heavier above it.
		painter.setBrush(Qt::NoBrush);
		painter.save();
		painter.setClipRect(QRectF(plot.plot.left() - 2, limitY, plot.plot.width() + 4, plot.plot.bottom() - limitY + 2));
		painter.setPen(QPen(QColor(t.accent), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawPolyline(points);
		painter.restore();
		painter.save();
		painter.setClipRect(QRectF(plot.plot.left() - 2, plot.plot.top() - 2, plot.plot.width() + 4, limitY - plot.plot.top() + 2));
		painter.setPen(QPen(danger, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawPolyline(points);
		painter.restore();

		painter.restore();
	}

	int readoutsHeight(int, int count, const QFont&) const override
	{
		return count > 0 ? 104 : 0;
	}

	void paintReadouts(QPainter& painter, const QRect& rect, const QVector<BenchReadout>& readouts, const QFont&, const SkinTokens& t) const override
	{
		if (readouts.isEmpty())
			return;
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		FlatPaint::box(painter, QRectF(rect), QColor(t.card), QColor(t.border), FlatPaint::surfaceRadius);

		const QFont captionFont = FlatPaint::bodyFont(t, 13);
		const QFont valueFont = FlatPaint::numberFont(t, 26, QFont::DemiBold);
		const QFont unitFont = FlatPaint::bodyFont(t, 14);
		const QFont detailFont = FlatPaint::numberFont(t, 13);
		const QFontMetrics valueFm(valueFont);
		const QFontMetrics detailFm(detailFont);
		const QFontMetrics captionFm(captionFont);
		const double cell = double(rect.width()) / readouts.size();

		for (int i = 0; i < readouts.size(); i++)
		{
			const BenchReadout& r = readouts[i];
			const int left = rect.left() + int(std::lround(cell * i));
			const int width = int(std::lround(cell * (i + 1))) - int(std::lround(cell * i));
			if (i > 0)
			{
				painter.setRenderHint(QPainter::Antialiasing, false);
				painter.setPen(QPen(QColor(t.border), 1));
				painter.drawLine(left, rect.top() + 14, left, rect.bottom() - 14);
				painter.setRenderHint(QPainter::Antialiasing, true);
			}
			const int textLeft = left + 16;
			const int textWidth = width - 28;

			painter.setFont(captionFont);
			painter.setPen(QColor(t.mutedText));
			painter.drawText(QRect(textLeft, rect.top() + 13, textWidth, 18), Qt::AlignLeft | Qt::AlignVCenter,
				captionFm.elidedText(r.label, Qt::ElideRight, textWidth));

			painter.setFont(valueFont);
			painter.setPen(QColor(t.text));
			const QRect valueRect(textLeft, rect.top() + 33, textWidth, 34);
			painter.drawText(valueRect, Qt::AlignLeft | Qt::AlignVCenter, r.value);
			painter.setFont(unitFont);
			painter.setPen(QColor(t.mutedText));
			// The unit shares the number's baseline.
			const int baseline = valueRect.top() + (valueRect.height() - valueFm.height()) / 2 + valueFm.ascent();
			painter.drawText(QPoint(textLeft + valueFm.horizontalAdvance(r.value) + 5, baseline), r.unit);

			int detailLeft = textLeft;
			const bool problem = r.tone == DeviceReport::Dead || r.tone == DeviceReport::Degraded;
			if (problem)
			{
				FlatPaint::lamp(painter, QPointF(textLeft + 4.0, rect.top() + 81.5), DeviceSkinPainter::toneColor(r.tone, t));
				detailLeft += 15;
			}
			painter.setFont(detailFont);
			painter.setPen(QColor(problem ? t.text : t.mutedText));
			painter.drawText(QRect(detailLeft, rect.top() + 72, textLeft + textWidth - detailLeft, 19), Qt::AlignLeft | Qt::AlignVCenter,
				detailFm.elidedText(r.detail, Qt::ElideRight, textLeft + textWidth - detailLeft));
		}
		painter.restore();
	}
};
}

const BenchSkinPainter* flatBenchSkinPainter()
{
	static FlatBenchSkin painter;
	return &painter;
}
