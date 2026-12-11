/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Precision Minimal benchmark: a printed measurement report. Constitution:
	docs/skins/minimal.md.

	- The subject is two lines of type: "file @ device", then the facts as a
	  ":: " remark in the secondary ink.
	- The chart is a plotter sheet inside a square hairline frame. The limit
	  is the sheet's one full-ink straight rule and its number the one
	  full-ink number in the margin; the measurement is a 1px ink trace with
	  no fill. Blocks over the limit are a reverse-video error block: the
	  area between the rule and the trace is filled and the trace crosses it
	  in the sheet's ground colour. While measuring, a one-cell cursor block
	  in the accent sits at the head of the trace (accent only while active).
	- The numbers are a table, one per line: caption, value column aligned
	  on the right, unit, and a second figure where there is one. Zebra stripes, hairlines
	  top and bottom.
*/

#include "BenchSkinPainter.h"

#include <cmath>

#include "Editor/skins/shared/SkinPaint.h"

namespace
{
QFont mono(const SkinTokens& t, double pointSize, bool bold = false)
{
	QFont font(t.monoFontFamily);
	font.setPointSizeF(pointSize);
	font.setWeight(bold ? QFont::Bold : QFont::Medium);
	return font;
}

QFont caps(const SkinTokens& t, double pointSize)
{
	QFont font = mono(t, pointSize);
	font.setLetterSpacing(QFont::AbsoluteSpacing, 1.0);
	return font;
}

// The danger ink sunk into the sheet's register: hue kept, chroma and
// lightness pulled down, as the analysis sheet's error block does.
QColor sunkDanger(const SkinTokens& t)
{
	return mixColor(QColor(t.danger), QColor(t.text), skinIsDark(t) ? 0.10 : 0.45);
}

class MinimalBenchSkin : public BenchSkinPainter
{
public:
	QMargins windowMargins() const override { return QMargins(16, 14, 16, 14); }
	int partGap() const override { return 10; }

	int subjectHeight(const QFont& base) const override
	{
		return QFontMetrics(mono(DeviceSkinPainter::activeTokens(), base.pointSizeF())).height() * 2 + 4;
	}

	int subjectWidth(const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		const QFontMetrics bold(mono(t, base.pointSizeF(), true));
		const QFontMetrics fm(mono(t, base.pointSizeF()));
		const int first = bold.horizontalAdvance(s.config) + fm.horizontalAdvance(QStringLiteral(" @ ")) + bold.horizontalAdvance(s.connection)
			+ fm.horizontalAdvance(QStringLiteral("  ") + s.device);
		return qMax(first, fm.horizontalAdvance(QStringLiteral(":: ") + s.facts)) + 2;
	}

	void paintSubject(QPainter& painter, const QRect& rect, const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		const QFont boldFont = mono(t, base.pointSizeF(), true);
		const QFont font = mono(t, base.pointSizeF());
		const QFontMetrics bold(boldFont);
		const QFontMetrics fm(font);
		const QColor body(t.text);
		const QColor muted(t.mutedText);
		int x = rect.left();
		const auto print = [&](const QString& text, const QFont& f, const QColor& ink) {
			painter.setFont(f);
			painter.setPen(ink);
			painter.drawText(QRect(x, rect.top(), rect.right() - x + 1, fm.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
			x += QFontMetrics(f).horizontalAdvance(text);
		};
		print(s.config, boldFont, body);
		if (s.hasDevice())
			print(QStringLiteral(" @ "), font, muted);
		print(s.connection, boldFont, body);
		print(QStringLiteral("  ") + s.device, font, muted);
		painter.setFont(font);
		painter.setPen(muted);
		painter.drawText(QRect(rect.left(), rect.top() + fm.height() + 4, rect.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
			s.facts.isEmpty() ? QString() : QStringLiteral(":: ") + s.facts);
		Q_UNUSED(bold);
		painter.restore();
	}

	// The bar is type: a bracketed run of cells, filled ones in the accent
	// (the measurement is active), the rest as dots in the secondary ink.
	int progressHeight(const QFont& base) const override
	{
		return QFontMetrics(mono(DeviceSkinPainter::activeTokens(), base.pointSizeF())).height() + 6;
	}

	void paintProgress(QPainter& painter, const QRect& rect, double fraction, const QString& text, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		const QFont font = mono(t, base.pointSizeF(), true);
		const QFontMetrics fm(font);
		const int cell = fm.horizontalAdvance(QLatin1Char('0'));
		const int cells = 30;
		const int done = qBound(0, int(std::lround(cells * fraction)), cells);
		painter.setFont(font);
		int x = rect.left();
		painter.setPen(QColor(t.mutedText));
		painter.drawText(QRect(x, rect.top(), cell, rect.height()), Qt::AlignCenter, QStringLiteral("["));
		x += cell;
		painter.setPen(QColor(t.accent));
		painter.drawText(QRect(x, rect.top(), cell * done, rect.height()), Qt::AlignLeft | Qt::AlignVCenter, QString(done, QLatin1Char('#')));
		x += cell * done;
		painter.setPen(mixColor(QColor(skinIsDark(t) ? t.background : t.card), QColor(t.mutedText), 0.6));
		painter.drawText(QRect(x, rect.top(), cell * (cells - done), rect.height()), Qt::AlignLeft | Qt::AlignVCenter,
			QString(cells - done, QLatin1Char('.')));
		x += cell * (cells - done);
		painter.setPen(QColor(t.mutedText));
		painter.drawText(QRect(x, rect.top(), cell, rect.height()), Qt::AlignCenter, QStringLiteral("]"));
		x += cell * 3;
		painter.setPen(QColor(t.text));
		painter.drawText(QRect(x, rect.top(), rect.right() - x, rect.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
		painter.restore();
	}

	int chartHeight() const override
	{
		return 248;
	}

	void paintChart(QPainter& painter, const QRect& rect, const BenchChartState& state, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, false);
		const QColor body(t.text);
		const QColor muted(t.mutedText);
		const QColor ground(skinIsDark(t) ? t.background : t.card);
		const QFont captionFont = caps(t, base.pointSizeF() - 1.0);
		const QFont axisFont = mono(t, base.pointSizeF() - 1.5);
		const QFontMetrics axisFm(axisFont);
		const QFontMetrics captionFm(captionFont);

		painter.fillRect(rect, ground);
		// The sheet's frame: one square hairline.
		painter.setPen(QPen(QColor(t.border), 1));
		painter.drawRect(rect.adjusted(0, 0, -1, -1));

		// Top band: the sheet's caption, with a hairline under it.
		const int band = captionFm.height() + 10;
		painter.drawLine(rect.left(), rect.top() + band, rect.right(), rect.top() + band);
		painter.setFont(captionFont);
		painter.setPen(muted);
		painter.drawText(QRect(rect.left() + 10, rect.top(), rect.width() - 20, band), Qt::AlignLeft | Qt::AlignVCenter,
			state.caption.toUpper() + QStringLiteral(" (") + state.unitLabel.toUpper() + QStringLiteral(")"));

		const BenchPlot plot = plotFor(QRectF(rect.left() + 52, rect.top() + band + 14, rect.width() - 52 - 16, rect.height() - band - 14 - 28), state);
		const double step = chartStepMs(plot.topMs);
		const int limitY = int(std::lround(plot.yOfMs(state.budgetMs)));

		// Margin numbers; faint rules across the sheet. The limit's number
		// is printed with the limit rule below.
		painter.setFont(axisFont);
		for (double ms = 0.0; ms <= plot.topMs + 0.001; ms += step)
		{
			const int y = int(std::lround(plot.yOfMs(ms)));
			if (std::abs(y - limitY) < axisFm.height())
				continue;
			painter.setPen(QPen(mixColor(ground, QColor(t.border), 0.7), 1));
			painter.drawLine(int(plot.plot.left()), y, int(plot.plot.right()), y);
			painter.setPen(muted);
			painter.drawText(QRect(rect.left() + 6, y - 9, 38, 18), Qt::AlignRight | Qt::AlignVCenter,
				QString::number(ms, 'f', 1));
		}
		for (double second = 0.0; second <= plot.seconds + 0.001; second += 10.0)
		{
			const int x = int(std::lround(plot.xOfSecond(second)));
			painter.setPen(QPen(muted, 1));
			painter.drawLine(x, int(plot.plot.bottom()) + 1, x, int(plot.plot.bottom()) + 4);
			const QString label = QString::number(int(second)) + QStringLiteral(" ") + state.secondsLabel.toUpper();
			const int width = axisFm.horizontalAdvance(label);
			const int left = qBound(int(plot.plot.left()), x - width / 2, int(plot.plot.right()) - width);
			painter.drawText(QRect(left, int(plot.plot.bottom()) + 6, width + 2, 16), Qt::AlignLeft | Qt::AlignVCenter, label);
		}

		const QPolygonF points = tracePoints(plot, state);
		const bool anyOver = !overRuns(state).isEmpty();
		const QRectF above(plot.plot.left(), plot.plot.top() - 2, plot.plot.width() + 1, limitY - plot.plot.top() + 2);
		const QRectF below(plot.plot.left() - 1, limitY, plot.plot.width() + 2, plot.plot.bottom() - limitY + 2);

		if (anyOver && points.size() >= 2)
		{
			// Reverse video: the block between the rule and the trace.
			QPainterPath area;
			area.moveTo(points.first().x(), limitY);
			for (const QPointF& point : points)
				area.lineTo(point);
			area.lineTo(points.last().x(), limitY);
			area.closeSubpath();
			painter.save();
			painter.setClipRect(above);
			painter.fillPath(area, sunkDanger(t));
			painter.restore();
		}

		// The limit: the sheet's one full-ink rule and its full-ink number.
		painter.setPen(QPen(body, 1));
		painter.drawLine(int(plot.plot.left()), limitY, int(plot.plot.right()), limitY);
		painter.setFont(mono(t, base.pointSizeF() - 1.5, true));
		painter.drawText(QRect(rect.left() + 6, limitY - 9, 38, 18), Qt::AlignRight | Qt::AlignVCenter,
			QString::number(state.budgetMs, 'f', 1));
		painter.setFont(axisFont);
		const QString limitText = state.limitLabel.toUpper();
		painter.drawText(QRect(int(plot.plot.right()) - axisFm.horizontalAdvance(limitText) - 2, limitY - axisFm.height() - 3,
			axisFm.horizontalAdvance(limitText) + 2, axisFm.height()), Qt::AlignRight | Qt::AlignVCenter, limitText);

		if (points.size() >= 2)
		{
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setBrush(Qt::NoBrush);
			painter.save();
			painter.setClipRect(below);
			painter.setPen(QPen(body, 1.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
			painter.drawPolyline(points);
			painter.restore();
			painter.save();
			painter.setClipRect(above);
			painter.setPen(QPen(anyOver ? ground : body, 1.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
			painter.drawPolyline(points);
			painter.restore();
			painter.setRenderHint(QPainter::Antialiasing, false);

			if (state.running)
			{
				// The cursor block at the head of the trace.
				const int cell = axisFm.horizontalAdvance(QLatin1Char('0'));
				const QPoint head = points.last().toPoint();
				painter.fillRect(QRect(head.x() + 2, head.y() - cell, cell, cell * 2), QColor(t.accent));
			}
		}
		painter.restore();
	}

	int readoutsHeight(int, int count, const QFont& base) const override
	{
		if (count <= 0)
			return 0;
		return count * rowHeight(base) + 2;
	}

	void paintReadouts(QPainter& painter, const QRect& rect, const QVector<BenchReadout>& readouts, const QFont& base, const SkinTokens& t) const override
	{
		if (readouts.isEmpty())
			return;
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, false);
		const bool dark = skinIsDark(t);
		const QColor ground(dark ? t.background : t.card);
		const QColor stripe = mixColor(ground, QColor(dark ? t.surface : t.cardHover), 0.8);
		const QFont captionFont = caps(t, base.pointSizeF() - 1.0);
		const QFont valueFont = mono(t, base.pointSizeF(), true);
		const QFont font = mono(t, base.pointSizeF());
		const QFontMetrics captionFm(captionFont);
		const QFontMetrics valueFm(valueFont);
		const QFontMetrics fm(font);
		const int cell = fm.horizontalAdvance(QLatin1Char('0'));
		const int row = rowHeight(base);

		// Columns, measured from what is printed so no caption is cut.
		int captionWidth = 0;
		int valueWidth = 0;
		int unitWidth = 0;
		for (const BenchReadout& r : readouts)
		{
			captionWidth = qMax(captionWidth, captionFm.horizontalAdvance(r.label.toUpper()));
			valueWidth = qMax(valueWidth, valueFm.horizontalAdvance(r.value));
			unitWidth = qMax(unitWidth, fm.horizontalAdvance(r.unit));
		}
		const int captionLeft = rect.left() + cell * 4;
		const int valueRight = captionLeft + captionWidth + cell * 4 + valueWidth;
		const int unitLeft = valueRight + cell;
		const int detailLeft = unitLeft + unitWidth + cell * 2;

		painter.fillRect(rect, ground);
		for (int i = 0; i < readouts.size(); i++)
		{
			const BenchReadout& r = readouts[i];
			const QRect line(rect.left(), rect.top() + 1 + i * row, rect.width(), row);
			if (i % 2 == 1)
				painter.fillRect(line, stripe);
			// Line number in the gutter, zero padded.
			painter.setFont(font);
			painter.setPen(mixColor(ground, QColor(t.mutedText), 0.7));
			painter.drawText(QRect(line.left(), line.top(), cell * 3, row), Qt::AlignRight | Qt::AlignVCenter,
				QString::number(i + 1).rightJustified(2, QLatin1Char('0')));

			painter.setFont(captionFont);
			painter.setPen(QColor(t.mutedText));
			painter.drawText(QRect(captionLeft, line.top(), captionWidth + cell, row), Qt::AlignLeft | Qt::AlignVCenter, r.label.toUpper());

			painter.setFont(valueFont);
			painter.setPen(QColor(t.text));
			painter.drawText(QRect(valueRight - valueWidth - cell, line.top(), valueWidth + cell, row), Qt::AlignRight | Qt::AlignVCenter, r.value);
			painter.setFont(font);
			painter.setPen(QColor(t.mutedText));
			painter.drawText(QRect(unitLeft, line.top(), unitWidth + cell, row), Qt::AlignLeft | Qt::AlignVCenter, r.unit);

			if (!r.extra.isEmpty())
				painter.drawText(QRect(detailLeft, line.top(), line.right() - cell - detailLeft, row), Qt::AlignLeft | Qt::AlignVCenter, r.extra);
		}
		painter.setPen(QPen(QColor(t.border), 1));
		painter.drawLine(rect.left(), rect.top(), rect.right(), rect.top());
		painter.drawLine(rect.left(), rect.bottom(), rect.right(), rect.bottom());
		painter.restore();
	}

private:
	static int rowHeight(const QFont& base)
	{
		return QFontMetrics(mono(DeviceSkinPainter::activeTokens(), base.pointSizeF())).height() + 8;
	}
};
}

const BenchSkinPainter* minimalBenchSkinPainter()
{
	static MinimalBenchSkin painter;
	return &painter;
}
