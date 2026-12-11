/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Signal Matrix benchmark: a telemetry page of the board. Constitution:
	docs/skins/matrix.md.

	- The window is the board: the faint vertical lines of its 24px pitch
	  run behind the parts.
	- The subject is two posted lines: designators in the coordinate ink
	  (CFG, OUT) before the names, the facts in the mono face below.
	- The chart is a telemetry monitor: a sunken ground inside one 1px rule,
	  crisp integer grid, axis numbers as tag cells punched out of the grid.
	  The limit is a bus in the body ink with its figure in a tag cell. The
	  trace is the accent (signal data) with one wider echo stroke and is
	  never recoloured; where blocks cross the limit, the area between the
	  bus and the trace is hatched in the danger ink at the board's half
	  pitch. While measuring, a scan rule stands at the head of the trace.
	- The numbers are seats on the board, each with its coordinate: caption,
	  the value in a sunken mono cell. No seat has a frame at rest (rule 9).
*/

#include "BenchSkinPainter.h"

#include <cmath>

#include "Editor/skins/shared/SkinPaint.h"

namespace
{
constexpr int pitch = 24;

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

QFont code(const SkinTokens& t, double pointSize)
{
	QFont font = mono(t, pointSize, QFont::DemiBold);
	font.setLetterSpacing(QFont::AbsoluteSpacing, 0.6);
	return font;
}

// A tag cell: mono text on a filled ground, optionally inside a 1px rule.
void tagCell(QPainter& painter, const QRect& cell, const QString& text, const QFont& font, const QColor& ink,
	const QColor& fill, const QColor& rule = QColor())
{
	painter.fillRect(cell, fill);
	if (rule.isValid())
	{
		painter.setPen(QPen(rule, 1));
		painter.setBrush(Qt::NoBrush);
		painter.drawRect(cell.adjusted(0, 0, -1, -1));
	}
	painter.setFont(font);
	painter.setPen(ink);
	painter.drawText(cell, Qt::AlignCenter, text);
}

class MatrixBenchSkin : public BenchSkinPainter
{
public:
	QMargins windowMargins() const override { return QMargins(pitch, 18, pitch, 18); }

	void paintGround(QPainter& painter, const QRect& rect, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, false);
		painter.fillRect(rect, QColor(t.background));
		painter.setPen(QPen(withAlpha(t.border, skinIsDark(t) ? 60 : 90), 1));
		for (int x = rect.left() + pitch; x < rect.right(); x += pitch)
			painter.drawLine(x, rect.top(), x, rect.bottom());
		painter.restore();
	}

	int subjectHeight(const QFont&) const override
	{
		return pitch * 2;
	}

	int subjectWidth(const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		const QFontMetrics codeFm(code(t, base.pointSizeF() - 2.5));
		const QFontMetrics lead(sans(t, base.pointSizeF(), QFont::DemiBold));
		const QFontMetrics body(sans(t, base.pointSizeF() - 0.5));
		const QFontMetrics facts(mono(t, base.pointSizeF() - 1.0));
		const int first = codeFm.horizontalAdvance(QStringLiteral("CFG")) + 8 + lead.horizontalAdvance(s.config) + 22
			+ codeFm.horizontalAdvance(QStringLiteral("OUT")) + 8 + lead.horizontalAdvance(s.connection) + 10 + body.horizontalAdvance(s.device);
		return qMax(first, facts.horizontalAdvance(s.facts)) + 12;
	}

	void paintSubject(QPainter& painter, const QRect& rect, const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		// The lines are posted on the board: its ground under them, so the
		// pitch lines do not run through the type.
		painter.fillRect(rect, QColor(t.background));
		const QFont codeFont = code(t, base.pointSizeF() - 2.5);
		const QFont leadFont = sans(t, base.pointSizeF(), QFont::DemiBold);
		const QFont bodyFont = sans(t, base.pointSizeF() - 0.5);
		const QFont factsFont = mono(t, base.pointSizeF() - 1.0);
		const QFontMetrics codeFm(codeFont);
		const QFontMetrics lead(leadFont);
		const QColor muted(t.mutedText);
		const QRect first(rect.left(), rect.top(), rect.width(), pitch);
		int x = rect.left();
		const auto post = [&](const QString& designator, const QString& name) {
			painter.setFont(codeFont);
			painter.setPen(muted);
			painter.drawText(QRect(x, first.top(), rect.right() - x, pitch), Qt::AlignLeft | Qt::AlignVCenter, designator);
			x += codeFm.horizontalAdvance(designator) + 8;
			painter.setFont(leadFont);
			painter.setPen(QColor(t.text));
			painter.drawText(QRect(x, first.top(), rect.right() - x, pitch), Qt::AlignLeft | Qt::AlignVCenter, name);
			x += lead.horizontalAdvance(name);
		};
		post(QStringLiteral("CFG"), s.config);
		x += 22;
		if (s.hasDevice())
			post(QStringLiteral("OUT"), s.connection);
		x += 10;
		painter.setFont(bodyFont);
		painter.setPen(muted);
		painter.drawText(QRect(x, first.top(), rect.right() - x, pitch), Qt::AlignLeft | Qt::AlignVCenter, s.device);
		painter.setFont(factsFont);
		painter.drawText(QRect(rect.left(), rect.top() + pitch, rect.width(), pitch), Qt::AlignLeft | Qt::AlignVCenter, s.facts);
		painter.restore();
	}

	// A row of seats on the half pitch: filled in the accent for the part
	// that is done, empty sunken cells for the rest. The figures follow in
	// a sunken mono cell.
	int progressHeight(const QFont&) const override
	{
		return pitch;
	}

	void paintProgress(QPainter& painter, const QRect& rect, double fraction, const QString& text, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, false);
		painter.fillRect(rect, QColor(t.background));
		const int seats = 24;
		const int done = qBound(0, int(std::lround(seats * fraction)), seats);
		const QColor empty = skinIsDark(t) ? QColor(t.surfaceSunken) : mixColor(QColor(t.card), QColor(t.text), 0.10);
		for (int i = 0; i < seats; i++)
			painter.fillRect(QRect(rect.left() + i * (pitch / 2), rect.top() + 8, pitch / 2 - 2, pitch - 16), i < done ? QColor(t.accent) : empty);
		const QFont font = mono(t, base.pointSizeF() - 1.0, QFont::DemiBold);
		const QFontMetrics fm(font);
		const QRect cell(rect.left() + seats * (pitch / 2) + 10, rect.top() + 1, fm.horizontalAdvance(text) + 16, pitch - 2);
		painter.fillRect(cell, empty);
		painter.setFont(font);
		painter.setPen(QColor(t.text));
		painter.drawText(cell, Qt::AlignCenter, text);
		painter.restore();
	}

	int chartHeight() const override
	{
		return pitch * 11;
	}

	void paintChart(QPainter& painter, const QRect& rect, const BenchChartState& state, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, false);
		const bool dark = skinIsDark(t);
		const QColor ground(t.graph);
		const QColor muted(t.mutedText);
		const QColor accent(t.accent);
		const QColor danger(t.danger);
		const double lift = state.hover;

		painter.fillRect(rect, ground);
		painter.setPen(QPen(QColor(dark ? t.border : t.mutedText), 1));
		painter.drawRect(rect.adjusted(0, 0, -1, -1));

		const QFont mastFont = code(t, base.pointSizeF() - 2.5);
		const QFont tagFont = mono(t, base.pointSizeF() - 2.0);
		const QFontMetrics tagFm(tagFont);
		painter.setFont(mastFont);
		painter.setPen(muted);
		painter.drawText(QRect(rect.left() + 12, rect.top() + 1, rect.width() - 24, pitch), Qt::AlignLeft | Qt::AlignVCenter,
			QStringLiteral("BUFFER TIME"));

		// Footer board line: a sunken strip under a rule.
		const QRect footer(rect.left() + 1, rect.bottom() - pitch, rect.width() - 2, pitch);
		painter.fillRect(footer, QColor(t.surfaceSunken));
		painter.setPen(QPen(QColor(t.border), 1));
		painter.drawLine(footer.left(), footer.top(), footer.right(), footer.top());
		painter.setFont(tagFont);
		painter.setPen(mixColor(muted, QColor(t.text), lift));
		painter.drawText(footer.adjusted(11, 0, -11, 0), Qt::AlignLeft | Qt::AlignVCenter,
			QStringLiteral("> ") + state.caption);
		painter.setPen(muted);
		painter.drawText(footer.adjusted(11, 0, -11, 0), Qt::AlignRight | Qt::AlignVCenter,
			axisNumber(state.seconds) + QStringLiteral(" S / ") + axisNumber(chartTopMs(state)) + QStringLiteral(" MS"));

		const BenchPlot plot = plotFor(QRectF(rect.left() + 48, rect.top() + pitch + 6, rect.width() - 48 - 18, rect.height() - pitch * 3 - 10), state);
		const double step = chartStepMs(plot.topMs);
		const int limitY = int(std::lround(plot.yOfMs(state.budgetMs)));

		// Grid, then the tag cells punched out of it.
		for (double ms = 0.0; ms <= plot.topMs + 0.001; ms += step)
		{
			const int y = int(std::lround(plot.yOfMs(ms)));
			painter.setPen(QPen(withAlpha(muted, ms == 0.0 ? 110 : 55), 1));
			painter.drawLine(int(plot.plot.left()), y, int(plot.plot.right()), y);
		}
		for (double second = 0.0; second <= plot.seconds + 0.001; second += 5.0)
		{
			const int x = int(std::lround(plot.xOfSecond(second)));
			painter.setPen(QPen(std::fmod(second, 10.0) == 0.0 ? withAlpha(muted, 55) : QColor(t.graphGridMinor), 1));
			painter.drawLine(x, int(plot.plot.top()), x, int(plot.plot.bottom()));
		}
		for (double ms = 0.0; ms <= plot.topMs + 0.001; ms += step)
		{
			const int y = int(std::lround(plot.yOfMs(ms)));
			if (std::abs(y - limitY) < tagFm.height() + 2)
				continue;
			const QString label = axisNumber(ms);
			const int width = tagFm.horizontalAdvance(label) + 8;
			tagCell(painter, QRect(int(plot.plot.left()) - width - 4, y - tagFm.height() / 2 - 1, width, tagFm.height() + 2), label,
				tagFont, muted, ground);
		}
		for (double second = 0.0; second <= plot.seconds + 0.001; second += 10.0)
		{
			const int x = int(std::lround(plot.xOfSecond(second)));
			const QString label = axisNumber(second);
			const int width = tagFm.horizontalAdvance(label) + 8;
			const int left = qBound(int(plot.plot.left()), x - width / 2, int(plot.plot.right()) - width + 1);
			tagCell(painter, QRect(left, int(plot.plot.bottom()) + 4, width, tagFm.height() + 2), label, tagFont, muted, ground);
		}

		const QPolygonF points = tracePoints(plot, state);
		const bool anyOver = !overRuns(state).isEmpty();

		if (anyOver && points.size() >= 2)
		{
			// The hazard hatch between the bus and the trace: where, and by
			// how much.
			QPainterPath area;
			area.moveTo(points.first().x(), limitY);
			for (const QPointF& point : points)
				area.lineTo(point);
			area.lineTo(points.last().x(), limitY);
			area.closeSubpath();
			painter.save();
			painter.setClipRect(QRectF(plot.plot.left(), plot.plot.top(), plot.plot.width(), limitY - plot.plot.top()));
			painter.setClipPath(area, Qt::IntersectClip);
			painter.fillRect(plot.plot, withAlpha(danger, dark ? 40 : 30));
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setPen(QPen(danger, 1.0));
			const double span = plot.plot.height();
			for (double x = plot.plot.left() - span; x < plot.plot.right(); x += 4.0)
				painter.drawLine(QPointF(x, plot.plot.bottom()), QPointF(x + span, plot.plot.top()));
			painter.restore();
		}

		// The limit bus: body ink, one step above the grid, with its figure.
		painter.setPen(QPen(QColor(t.text), 1));
		painter.drawLine(int(plot.plot.left()), limitY, int(plot.plot.right()), limitY);
		const QString limitNumber = axisNumber(state.budgetMs);
		const int numberWidth = tagFm.horizontalAdvance(limitNumber) + 8;
		tagCell(painter, QRect(int(plot.plot.left()) - numberWidth - 4, limitY - tagFm.height() / 2 - 1, numberWidth, tagFm.height() + 2),
			limitNumber, mono(t, base.pointSizeF() - 2.0, QFont::DemiBold), QColor(t.text), ground);
		const int limitWidth = tagFm.horizontalAdvance(state.limitLabel) + 12;
		tagCell(painter, QRect(int(plot.plot.right()) - limitWidth + 1, limitY - tagFm.height() - 6, limitWidth, tagFm.height() + 4),
			state.limitLabel, tagFont, QColor(t.text), QColor(t.surfaceSunken));

		if (points.size() >= 2)
		{
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(withAlpha(accent, qRound(50 + 30 * lift)), 3.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
			painter.drawPolyline(points);
			painter.setPen(QPen(accent, 1.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
			painter.drawPolyline(points);
			painter.setRenderHint(QPainter::Antialiasing, false);

			if (state.running)
			{
				// The scan rule at the head of the trace, with its reticle.
				const QPoint head = points.last().toPoint();
				painter.setPen(QPen(accent, 1));
				painter.drawLine(head.x(), int(plot.plot.top()), head.x(), int(plot.plot.bottom()));
				const QRect reticle(head.x() - 5, head.y() - 5, 11, 11);
				painter.fillRect(reticle.adjusted(1, 1, -1, -1), ground);
				painter.drawRect(reticle.adjusted(0, 0, -1, -1));
				painter.fillRect(QRect(head.x() - 1, head.y() - 1, 3, 3), accent);
			}
		}
		painter.restore();
	}

	int readoutsHeight(int, int count, const QFont&) const override
	{
		return count > 0 ? pitch * 3 : 0;
	}

	void paintReadouts(QPainter& painter, const QRect& rect, const QVector<BenchReadout>& readouts, const QFont& base, const SkinTokens& t) const override
	{
		if (readouts.isEmpty())
			return;
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, false);
		const QColor muted(t.mutedText);
		const QFont coordFont = code(t, base.pointSizeF() - 2.5);
		const QFont labelFont = sans(t, base.pointSizeF() - 1.0);
		const QFont valueFont = mono(t, base.pointSizeF() + 3.0, QFont::Bold);
		const QFont unitFont = mono(t, base.pointSizeF() - 1.0);
		const QFont detailFont = mono(t, base.pointSizeF() - 1.5);
		const QFontMetrics coordFm(coordFont);
		const QFontMetrics labelFm(labelFont);
		const QFontMetrics unitFm(unitFont);

		// The seats share one posted strip of the board.
		painter.fillRect(rect, QColor(t.card));
		painter.setPen(QPen(QColor(skinIsDark(t) ? t.border : t.mutedText), 1));
		painter.drawRect(rect.adjusted(0, 0, -1, -1));

		const QVector<QRect> cells = readoutCells(rect.adjusted(6, 0, -6, 0), readouts, 0);
		for (int i = 0; i < readouts.size(); i++)
		{
			const BenchReadout& r = readouts[i];
			const int left = cells[i].left() + 6;
			const int width = cells[i].width() - 12;

			painter.setFont(labelFont);
			painter.setPen(QColor(t.text));
			painter.drawText(QRect(left, rect.top() + 1, width, pitch), Qt::AlignLeft | Qt::AlignVCenter,
				labelFm.elidedText(r.label, Qt::ElideRight, width));

			// The authoritative figure: mono in a sunken cell, 28px.
			const QRect valueCell(left, rect.top() + pitch + 4, width, 28);
			painter.fillRect(valueCell, skinIsDark(t) ? QColor(t.surfaceSunken) : mixColor(QColor(t.card), QColor(t.text), 0.07));
			const int unitWidth = unitFm.horizontalAdvance(r.unit);
			painter.setFont(unitFont);
			painter.setPen(muted);
			painter.drawText(QRect(valueCell.right() - 7 - unitWidth, valueCell.top(), unitWidth + 2, valueCell.height()),
				Qt::AlignLeft | Qt::AlignVCenter, r.unit);
			// The seat's coordinate, then a second figure where there is one,
			// at the left end of the cell in the coordinate ink.
			const QString coordinate = QStringLiteral("M%1").arg(i + 1);
			painter.setFont(coordFont);
			painter.drawText(valueCell.adjusted(7, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, coordinate);
			if (!r.extra.isEmpty())
			{
				painter.setFont(detailFont);
				const int extraLeft = valueCell.left() + 7 + coordFm.horizontalAdvance(coordinate) + 8;
				const int valueLeft = valueCell.right() - 7 - unitWidth - 6 - QFontMetrics(valueFont).horizontalAdvance(r.value);
				painter.drawText(QRect(extraLeft, valueCell.top(), valueLeft - 8 - extraLeft, valueCell.height()), Qt::AlignLeft | Qt::AlignVCenter,
					QFontMetrics(detailFont).elidedText(r.extra, Qt::ElideRight, valueLeft - 8 - extraLeft));
			}
			painter.setFont(valueFont);
			painter.setPen(QColor(t.text));
			painter.drawText(QRect(valueCell.left() + 7, valueCell.top(), valueCell.width() - 14 - unitWidth - 6, valueCell.height()),
				Qt::AlignRight | Qt::AlignVCenter, r.value);
		}
		painter.restore();
	}
};
}

const BenchSkinPainter* matrixBenchSkinPainter()
{
	static MatrixBenchSkin painter;
	return &painter;
}
