/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Studio Glass benchmark: a monitoring window in the glass console.
	Constitution: docs/skins/studio.md.

	- The subject is type on the console: the names in the body ink, the
	  facts in the mono face one step dimmer. No surface under it (rule 6).
	- The chart is a sunken glass window. The trace is its only light: the
	  stroke ladder of the knob arc laid along the measurement, with the
	  light falling off under it. The limit is a still, unlit line with its
	  number; where blocks cross it the glass above warms in the danger
	  colour and the trace burns in it.
	- The numbers stand on one glass slab (alpha fill, top reflection, 8px):
	  dim label, lit mono value. No dividers and no tiles: a value is told
	  from its neighbour by the space between them.
*/

#include "BenchSkinPainter.h"

#include <cmath>

#include "Editor/skins/shared/SkinPaint.h"

namespace
{
QFont sans(const SkinTokens& t, double pointSize, QFont::Weight weight = QFont::Medium)
{
	QFont font(t.fontFamily);
	font.setPointSizeF(pointSize);
	font.setWeight(weight);
	return font;
}

QFont mono(const SkinTokens& t, double pointSize, QFont::Weight weight = QFont::Medium)
{
	QFont font(t.monoFontFamily);
	font.setPointSizeF(pointSize);
	font.setWeight(weight);
	return font;
}

// The glow of a lit curve: the same path stroked wide and faint, then
// narrower and stronger (rule 3). lift is the hover step.
void strokeLight(QPainter& painter, const QPolygonF& points, const QColor& light, double lift)
{
	painter.setBrush(Qt::NoBrush);
	const auto stroke = [&](double width, int alpha) {
		painter.setPen(QPen(withAlpha(light, alpha), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawPolyline(points);
	};
	stroke(9.0, qRound(14 + 10 * lift));
	stroke(5.5, qRound(34 + 20 * lift));
	stroke(3.0, qRound(96 + 40 * lift));
	stroke(1.4, 255);
}

class StudioBenchSkin : public BenchSkinPainter
{
public:
	int subjectHeight(const QFont& base) const override
	{
		const SkinTokens& t = DeviceSkinPainter::activeTokens();
		return QFontMetrics(sans(t, base.pointSizeF() + 0.5, QFont::DemiBold)).height()
			+ QFontMetrics(mono(t, base.pointSizeF() - 1.0)).height() + 8;
	}

	int subjectWidth(const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		const QFontMetrics lead(sans(t, base.pointSizeF() + 0.5, QFont::DemiBold));
		const QFontMetrics body(sans(t, base.pointSizeF()));
		const QFontMetrics facts(mono(t, base.pointSizeF() - 1.0));
		const int first = lead.horizontalAdvance(s.config) + 26 + body.horizontalAdvance(s.connection) + 10
			+ body.horizontalAdvance(s.device);
		return qMax(first, facts.horizontalAdvance(s.facts)) + 4;
	}

	void paintSubject(QPainter& painter, const QRect& rect, const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		const QFont leadFont = sans(t, base.pointSizeF() + 0.5, QFont::DemiBold);
		const QFont bodyFont = sans(t, base.pointSizeF());
		const QFont factsFont = mono(t, base.pointSizeF() - 1.0);
		const QFontMetrics lead(leadFont);
		const QFontMetrics body(bodyFont);
		const QFontMetrics facts(factsFont);
		const QRect first(rect.left(), rect.top(), rect.width(), lead.height());

		painter.setFont(leadFont);
		painter.setPen(QColor(t.text));
		painter.drawText(first, Qt::AlignLeft | Qt::AlignVCenter, s.config);
		int x = rect.left() + lead.horizontalAdvance(s.config) + 13;
		// A short still line between the file and the device it plays on.
		painter.setPen(QPen(withAlpha(t.mutedText, 150), 1.0));
		if (s.hasDevice())
			painter.drawLine(QPointF(x - 5.0, first.center().y() + 1.5), QPointF(x + 5.0, first.center().y() + 1.5));
		x += 13;
		painter.setFont(bodyFont);
		painter.setPen(withAlpha(QColor(t.text), 225));
		painter.drawText(QRect(x, first.top(), rect.right() - x, first.height()), Qt::AlignLeft | Qt::AlignVCenter, s.connection);
		x += body.horizontalAdvance(s.connection) + 10;
		painter.setPen(QColor(t.mutedText));
		painter.drawText(QRect(x, first.top(), rect.right() - x, first.height()), Qt::AlignLeft | Qt::AlignVCenter, s.device);

		painter.setFont(factsFont);
		painter.drawText(QRect(rect.left(), first.bottom() + 5, rect.width(), facts.height()), Qt::AlignLeft | Qt::AlignVCenter, s.facts);
		painter.restore();
	}

	// A sunken glass channel; the part that is done is lit from within.
	int progressHeight(const QFont& base) const override
	{
		return QFontMetrics(mono(DeviceSkinPainter::activeTokens(), base.pointSizeF())).height() + 12;
	}

	void paintProgress(QPainter& painter, const QRect& rect, double fraction, const QString& text, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		const QColor accent(t.accent);
		const QRectF channel(rect.left() + 2.5, rect.center().y() - 3.5, 300.0, 8.0);
		painter.setPen(QPen(withAlpha(t.border, 230), 1.0));
		painter.setBrush(QColor(t.graph));
		painter.drawRoundedRect(channel, 4.0, 4.0);
		const QRectF lit(channel.left() + 1.0, channel.top() + 1.0, qMax(6.0, (channel.width() - 2.0) * qBound(0.0, fraction, 1.0)), channel.height() - 2.0);
		painter.setPen(Qt::NoPen);
		painter.setBrush(withAlpha(accent, 40));
		painter.drawRoundedRect(lit.adjusted(-3.0, -3.0, 3.0, 3.0), 6.0, 6.0);
		QLinearGradient light(lit.topLeft(), lit.topRight());
		light.setColorAt(0.0, withAlpha(accent, 150));
		light.setColorAt(1.0, accent);
		painter.setBrush(light);
		painter.drawRoundedRect(lit, 3.0, 3.0);
		painter.setFont(mono(t, base.pointSizeF()));
		painter.setPen(QColor(t.text));
		painter.drawText(QRectF(channel.right() + 16.0, rect.top(), rect.right() - channel.right() - 16.0, rect.height()),
			Qt::AlignLeft | Qt::AlignVCenter, text);
		painter.restore();
	}

	int chartHeight() const override
	{
		return 252;
	}

	void paintChart(QPainter& painter, const QRect& rect, const BenchChartState& state, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		const bool dark = skinIsDark(t);
		const QColor accent(t.accent);
		const QColor danger(t.danger);
		const QColor muted(t.mutedText);
		const double lift = state.hover;

		// The sunken window: the graph ground under a shade that hangs from
		// its top edge, inside a quiet line.
		const QRectF window = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
		QPainterPath windowPath;
		windowPath.addRoundedRect(window, 8.0, 8.0);
		painter.fillPath(windowPath, QColor(t.graph));
		painter.save();
		painter.setClipPath(windowPath);
		QLinearGradient shade(window.topLeft(), QPointF(window.left(), window.top() + 26.0));
		shade.setColorAt(0.0, QColor(0, 0, 0, dark ? 70 : 20));
		shade.setColorAt(1.0, QColor(0, 0, 0, 0));
		painter.fillRect(window, shade);
		if (dark)
		{
			// The frost inside the glass answers the pointer.
			QLinearGradient frost(window.topLeft(), QPointF(window.left(), window.top() + window.height() * 0.45));
			frost.setColorAt(0.0, QColor(255, 255, 255, qRound(6 + 8 * lift)));
			frost.setColorAt(1.0, QColor(255, 255, 255, 0));
			painter.fillRect(window, frost);
		}
		painter.restore();

		const QFont captionFont = sans(t, base.pointSizeF() - 1.0, QFont::DemiBold);
		const QFont axisFont = mono(t, base.pointSizeF() - 2.0);
		const QFontMetrics axisFm(axisFont);
		const BenchPlot plot = plotFor(QRectF(rect).adjusted(48.0, 38.0, -20.0, -30.0), state);
		const double step = chartStepMs(plot.topMs);

		painter.setFont(captionFont);
		painter.setPen(muted);
		painter.drawText(QRectF(rect.left() + 18.0, rect.top() + 10.0, rect.width() - 36.0, 20.0), Qt::AlignLeft | Qt::AlignVCenter,
			state.caption);

		// Grid behind the data: crisp 1px, numbers in the dim mono face.
		painter.setRenderHint(QPainter::Antialiasing, false);
		painter.setFont(axisFont);
		for (double ms = 0.0; ms <= plot.topMs + 0.001; ms += step)
		{
			const int y = int(std::lround(plot.yOfMs(ms)));
			painter.setPen(QPen(QColor(ms == 0.0 ? t.graphGridMajor : t.graphGridMinor), 1));
			painter.drawLine(int(plot.plot.left()), y, int(plot.plot.right()), y);
			painter.setPen(withAlpha(muted, 200));
			painter.drawText(QRect(rect.left() + 6, y - 9, 34, 18), Qt::AlignRight | Qt::AlignVCenter, axisNumber(ms));
		}
		for (double second = 0.0; second <= plot.seconds + 0.001; second += 10.0)
		{
			const int x = int(std::lround(plot.xOfSecond(second)));
			if (second > 0.0 && second < plot.seconds)
			{
				painter.setPen(QPen(QColor(t.graphGridMinor), 1));
				painter.drawLine(x, int(plot.plot.top()), x, int(plot.plot.bottom()));
			}
			const QString label = axisNumber(second) + QStringLiteral(" ") + state.secondsLabel;
			const int width = axisFm.horizontalAdvance(label);
			const int left = qBound(int(plot.plot.left()), x - width / 2, int(plot.plot.right()) - width);
			painter.setPen(withAlpha(muted, 200));
			painter.drawText(QRect(left, int(plot.plot.bottom()) + 6, width + 2, 16), Qt::AlignLeft | Qt::AlignVCenter, label);
		}
		painter.setRenderHint(QPainter::Antialiasing, true);

		const double limitY = std::lround(plot.yOfMs(state.budgetMs)) + 0.5;
		const QPolygonF points = tracePoints(plot, state);
		const bool anyOver = !overRuns(state).isEmpty();

		if (anyOver)
		{
			// The glass above the limit warms where blocks cross it.
			QLinearGradient wash(QPointF(0.0, plot.plot.top()), QPointF(0.0, limitY));
			wash.setColorAt(0.0, withAlpha(danger, 0));
			wash.setColorAt(1.0, withAlpha(danger, dark ? 34 : 24));
			painter.fillRect(QRectF(plot.plot.left(), plot.plot.top(), plot.plot.width(), limitY - plot.plot.top()), wash);
		}

		// The limit: a still line in the body ink, with its number at the
		// far end. It carries no glow - it is a mark, the trace is the light.
		painter.setPen(QPen(withAlpha(QColor(t.text), dark ? 150 : 170), 1.0));
		painter.drawLine(QPointF(plot.plot.left(), limitY), QPointF(plot.plot.right(), limitY));
		painter.setFont(axisFont);
		painter.setPen(withAlpha(QColor(t.text), 220));
		painter.drawText(QRectF(plot.plot.left(), limitY - 19.0, plot.plot.width() - 2.0, 16.0), Qt::AlignRight | Qt::AlignVCenter,
			state.limitLabel);

		if (points.size() >= 2)
		{
			// The light falling off under the trace.
			QPainterPath under;
			under.moveTo(points.first().x(), plot.plot.bottom());
			for (const QPointF& point : points)
				under.lineTo(point);
			under.lineTo(points.last().x(), plot.plot.bottom());
			under.closeSubpath();
			QLinearGradient fall(QPointF(0.0, plot.plot.top()), QPointF(0.0, plot.plot.bottom()));
			fall.setColorAt(0.0, withAlpha(accent, qRound(64 + 24 * lift)));
			fall.setColorAt(1.0, withAlpha(accent, 0));
			painter.save();
			painter.setClipRect(QRectF(plot.plot.left(), limitY, plot.plot.width(), plot.plot.bottom() - limitY));
			painter.fillPath(under, fall);
			painter.restore();

			painter.save();
			painter.setClipRect(QRectF(plot.plot.left() - 6, limitY, plot.plot.width() + 12, plot.plot.bottom() - limitY + 6));
			strokeLight(painter, points, accent, lift);
			painter.restore();
			if (anyOver)
			{
				painter.save();
				painter.setClipRect(QRectF(plot.plot.left() - 6, plot.plot.top() - 6, plot.plot.width() + 12, limitY - plot.plot.top() + 6));
				strokeLight(painter, points, danger, lift);
				painter.restore();
			}

			if (state.running)
			{
				// Where the measurement is now: the light gathers at the
				// end of the trace.
				const QPointF head = points.last();
				painter.setPen(Qt::NoPen);
				painter.setBrush(withAlpha(accent, 50));
				painter.drawEllipse(head, 7.0, 7.0);
				painter.setBrush(withAlpha(accent, 130));
				painter.drawEllipse(head, 4.2, 4.2);
				painter.setBrush(mixColor(accent, QColor(255, 255, 255), 0.6));
				painter.drawEllipse(head, 2.0, 2.0);
			}
		}

		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(withAlpha(t.border, dark ? 230 : 255), 1.0));
		painter.drawRoundedRect(window, 8.0, 8.0);
		painter.restore();
	}

	int readoutsHeight(int, int count, const QFont& base) const override
	{
		if (count <= 0)
			return 0;
		const SkinTokens& t = DeviceSkinPainter::activeTokens();
		return 14 + QFontMetrics(sans(t, base.pointSizeF() - 1.0)).height() + 5
			+ QFontMetrics(mono(t, base.pointSizeF() + 6.0, QFont::DemiBold)).height() + 13;
	}

	void paintReadouts(QPainter& painter, const QRect& rect, const QVector<BenchReadout>& readouts, const QFont& base, const SkinTokens& t) const override
	{
		if (readouts.isEmpty())
			return;
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		const bool dark = skinIsDark(t);

		// The glass formula: alpha fill, the top reflection, 8px.
		const QRectF slab = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
		QPainterPath slabPath;
		slabPath.addRoundedRect(slab, 8.0, 8.0);
		painter.fillPath(slabPath, withAlphaF(QColor(t.card), 0.88));
		painter.save();
		painter.setClipPath(slabPath);
		if (dark)
		{
			QLinearGradient sheen(slab.topLeft(), QPointF(slab.left(), slab.top() + slab.height() * 0.45));
			sheen.setColorAt(0.0, QColor(255, 255, 255, 15));
			sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
			painter.fillRect(slab, sheen);
		}
		QLinearGradient thickness(QPointF(slab.left(), slab.bottom() - slab.height() * 0.38), slab.bottomLeft());
		thickness.setColorAt(0.0, QColor(0, 0, 0, 0));
		thickness.setColorAt(1.0, dark ? QColor(0, 0, 0, 52) : QColor(24, 32, 51, 26));
		painter.fillRect(slab, thickness);
		painter.restore();
		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(withAlpha(t.border, dark ? 220 : 255), 1.0));
		painter.drawRoundedRect(slab, 8.0, 8.0);
		const double reflY = slab.top() + 1.0;
		QLinearGradient reflection(slab.left(), reflY, slab.right(), reflY);
		reflection.setColorAt(0.0, QColor(255, 255, 255, 0));
		reflection.setColorAt(0.5, QColor(255, 255, 255, dark ? 56 : 242));
		reflection.setColorAt(1.0, QColor(255, 255, 255, 0));
		painter.setPen(QPen(QBrush(reflection), 1.0));
		painter.drawLine(QPointF(slab.left() + 8.0, reflY), QPointF(slab.right() - 8.0, reflY));

		const QFont labelFont = sans(t, base.pointSizeF() - 1.0);
		const QFont valueFont = mono(t, base.pointSizeF() + 6.0, QFont::DemiBold);
		const QFont unitFont = mono(t, base.pointSizeF() - 0.5);
		const QFont detailFont = mono(t, base.pointSizeF() - 1.5);
		const QFontMetrics labelFm(labelFont);
		const QFontMetrics valueFm(valueFont);
		const QFontMetrics detailFm(detailFont);
		const QVector<QRect> cells = readoutCells(rect.adjusted(8, 0, -8, 0), readouts, 0);

		for (int i = 0; i < readouts.size(); i++)
		{
			const BenchReadout& r = readouts[i];
			const int left = cells[i].left() + 14;
			const int width = cells[i].width() - 20;
			int y = rect.top() + 14;

			painter.setFont(labelFont);
			painter.setPen(QColor(t.mutedText));
			painter.drawText(QRect(left, y, width, labelFm.height()), Qt::AlignLeft | Qt::AlignVCenter,
				labelFm.elidedText(r.label, Qt::ElideRight, width));
			y += labelFm.height() + 5;

			painter.setFont(valueFont);
			const int baseline = y + valueFm.ascent();
			painter.setPen(QColor(t.text));
			painter.drawText(QPoint(left, baseline), r.value);
			int x = left + valueFm.horizontalAdvance(r.value) + 6;
			painter.setFont(unitFont);
			painter.setPen(QColor(t.mutedText));
			painter.drawText(QPoint(x, baseline), r.unit);
			if (!r.extra.isEmpty())
			{
				x += QFontMetrics(unitFont).horizontalAdvance(r.unit) + 10;
				painter.setFont(detailFont);
				painter.drawText(QPoint(x, baseline), detailFm.elidedText(r.extra, Qt::ElideRight, left + width - x));
			}
		}
		painter.restore();
	}
};
}

const BenchSkinPainter* studioBenchSkinPainter()
{
	static StudioBenchSkin painter;
	return &painter;
}
