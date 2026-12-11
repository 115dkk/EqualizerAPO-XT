/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Hardware Rack benchmark: one test set in the rack. Constitution:
	docs/skins/rack.md.

	- The whole window is the unit's faceplate: brushed metal between two
	  ears with their screws. Everything else is a part mounted on it.
	- The subject is printed on the plate in the plate's ink (it is the
	  user's data, so it is neither engraved nor tracked).
	- The chart is a scope: phosphor glass let into a machined bezel (the
	  display clause - a dark well in both finishes), a green beam with its
	  afterglow, the limit as a graticule line with its figure. Blocks over
	  the limit overdrive the beam: the zone above the limit and the beam
	  inside it burn in the danger red. The designation under the glass is
	  hardware print and is not translated.
	- The numbers are LCD windows let into the plate: the caption printed
	  above each, lit segments in the well. State is said by the verdict's
	  lamp alone; no part here repeats it.
*/

#include "BenchSkinPainter.h"

#include <cmath>

#include "Editor/skins/rack/RackPalette.h"
#include "Editor/skins/rack/RackSkinDetail.h"
#include "Editor/skins/shared/SkinPaint.h"

namespace
{
QColor metalHi(const SkinTokens& t, bool dark)
{
	return dark ? mixColor(QColor(t.card), QColor(t.text), 0.55) : QColor(255, 255, 255);
}

QColor metalMid(const SkinTokens& t, bool dark)
{
	return dark ? mixColor(QColor(t.card), QColor(t.text), 0.20) : mixColor(QColor(t.card), QColor(t.border), 0.55);
}

QColor metalLo(const SkinTokens& t, bool dark)
{
	return dark ? QColor(t.card).darker(165) : mixColor(QColor(t.border), QColor(t.mutedText), 0.55);
}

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

QFont engraving(const SkinTokens& t, double pointSize)
{
	QFont font = sans(t, pointSize, QFont::DemiBold);
	font.setLetterSpacing(QFont::AbsoluteSpacing, 1.6);
	return font;
}

// A display let into the plate: the bezel's machined edge, the dark glass,
// the eave's shadow hanging from the top edge and the lit lower lip.
void paintWell(QPainter& painter, const QRectF& outer, bool dark, bool scope)
{
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);
	const QRectF bezel = outer.adjusted(0.5, 0.5, -0.5, -0.5);
	painter.setPen(QPen(RackPalette::GlassBezel(dark), 1.0));
	painter.setBrush(RackPalette::GlassBezel(dark));
	painter.drawRoundedRect(bezel, 3.0, 3.0);
	const QRectF glass = outer.adjusted(2.0, 2.0, -2.0, -2.0);
	QLinearGradient fill(glass.topLeft(), glass.bottomLeft());
	fill.setColorAt(0.0, scope ? RackPalette::GlassTop(dark) : RackPalette::LcdWindowGlass(dark));
	fill.setColorAt(1.0, scope ? RackPalette::GlassBottom(dark) : RackPalette::LcdWindowGlass(dark));
	painter.setPen(Qt::NoPen);
	painter.setBrush(fill);
	painter.drawRoundedRect(glass, 2.0, 2.0);
	QLinearGradient eave(glass.topLeft(), QPointF(glass.left(), glass.top() + 7.0));
	eave.setColorAt(0.0, RackPalette::shadow(150));
	eave.setColorAt(1.0, RackPalette::shadow(0));
	painter.fillRect(QRectF(glass.left(), glass.top(), glass.width(), 7.0), eave);
	painter.setPen(QPen(RackPalette::GlassBezelLip(dark), 1.0));
	painter.drawLine(QPointF(outer.left() + 3.0, outer.bottom() - 0.5), QPointF(outer.right() - 3.0, outer.bottom() - 0.5));
	painter.restore();
}

// The phosphor beam: stacked strokes, wide and faint under narrow and hot.
void strokeBeam(QPainter& painter, const QPolygonF& points, const QColor& beam, double lift, bool hotCore)
{
	painter.setBrush(Qt::NoBrush);
	const auto stroke = [&](double width, const QColor& ink) {
		painter.setPen(QPen(ink, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawPolyline(points);
	};
	stroke(6.0, withAlpha(beam, qRound(26 + 16 * lift)));
	stroke(3.2, withAlpha(beam, qRound(80 + 40 * lift)));
	stroke(1.5, beam);
	if (hotCore)
		stroke(0.7, QColor(255, 236, 226));
}

class RackBenchSkin : public BenchSkinPainter
{
public:
	QMargins windowMargins() const override { return QMargins(RackSkinDetail::EarWidth + 16, 18, RackSkinDetail::EarWidth + 16, 18); }

	void paintGround(QPainter& painter, const QRect& rect, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		const bool dark = skinIsDark(t);
		painter.fillRect(rect, QColor(t.background));
		const QRectF plate = QRectF(rect).adjusted(3.5, 3.5, -3.5, -3.5);
		QLinearGradient metal(plate.topLeft(), plate.bottomLeft());
		metal.setColorAt(0.0, mixColor(QColor(t.card), metalHi(t, dark), dark ? 0.06 : 0.5));
		metal.setColorAt(1.0, mixColor(QColor(t.card), metalLo(t, dark), dark ? 0.35 : 0.10));
		painter.setPen(QPen(RackPalette::Seam(dark), 1.0));
		painter.setBrush(metal);
		painter.drawRoundedRect(plate, 3.0, 3.0);
		RackSkinDetail::paintBrushing(painter, plate.adjusted(1, 1, -1, -1), dark, 41u);
		painter.setPen(QPen(dark ? RackPalette::light(26) : RackPalette::light(200), 1.0));
		painter.drawLine(QPointF(plate.left() + 3, plate.top() + 1), QPointF(plate.right() - 3, plate.top() + 1));

		// The ears: a seam down each side, a screw near each corner.
		const qreal ear = RackSkinDetail::EarWidth;
		painter.setPen(QPen(dark ? RackPalette::shadow(110) : withAlpha(metalLo(t, dark), 150), 1.0));
		painter.drawLine(QPointF(plate.left() + ear, plate.top() + 4), QPointF(plate.left() + ear, plate.bottom() - 4));
		painter.drawLine(QPointF(plate.right() - ear, plate.top() + 4), QPointF(plate.right() - ear, plate.bottom() - 4));
		painter.setPen(QPen(dark ? RackPalette::light(14) : RackPalette::light(160), 1.0));
		painter.drawLine(QPointF(plate.left() + ear + 1, plate.top() + 4), QPointF(plate.left() + ear + 1, plate.bottom() - 4));
		painter.drawLine(QPointF(plate.right() - ear + 1, plate.top() + 4), QPointF(plate.right() - ear + 1, plate.bottom() - 4));
		const qreal sx = ear / 2.0;
		RackSkinDetail::paintScrew(painter, QPointF(plate.left() + sx, plate.top() + 16), 4.2, 28, dark);
		RackSkinDetail::paintScrew(painter, QPointF(plate.left() + sx, plate.bottom() - 16), 4.2, 121, dark);
		RackSkinDetail::paintScrew(painter, QPointF(plate.right() - sx, plate.top() + 16), 4.2, 77, dark);
		RackSkinDetail::paintScrew(painter, QPointF(plate.right() - sx, plate.bottom() - 16), 4.2, 163, dark);
		painter.restore();
	}

	int subjectHeight(const QFont& base) const override
	{
		const SkinTokens& t = DeviceSkinPainter::activeTokens();
		return QFontMetrics(sans(t, base.pointSizeF() + 0.5, QFont::DemiBold)).height() + QFontMetrics(mono(t, base.pointSizeF() - 0.5)).height() + 6;
	}

	int subjectWidth(const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		const QFontMetrics lead(sans(t, base.pointSizeF() + 0.5, QFont::DemiBold));
		const QFontMetrics body(sans(t, base.pointSizeF()));
		const QFontMetrics facts(mono(t, base.pointSizeF() - 0.5));
		const int first = lead.horizontalAdvance(s.config) + 28 + body.horizontalAdvance(s.connection) + 10 + body.horizontalAdvance(s.device);
		return qMax(first, facts.horizontalAdvance(s.facts)) + 4;
	}

	void paintSubject(QPainter& painter, const QRect& rect, const BenchSubject& s, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		const QFont leadFont = sans(t, base.pointSizeF() + 0.5, QFont::DemiBold);
		const QFont bodyFont = sans(t, base.pointSizeF());
		const QFont factsFont = mono(t, base.pointSizeF() - 0.5);
		const QFontMetrics lead(leadFont);
		const QFontMetrics body(bodyFont);
		const QFontMetrics facts(factsFont);
		const QRect first(rect.left(), rect.top(), rect.width(), lead.height());
		painter.setFont(leadFont);
		painter.setPen(QColor(t.text));
		painter.drawText(first, Qt::AlignLeft | Qt::AlignVCenter, s.config);
		int x = rect.left() + lead.horizontalAdvance(s.config) + 14;
		// A patch jack between the file and the output it is patched to.
		if (s.hasDevice())
			RackSkinDetail::paintJack(painter, QPointF(x, first.center().y() + 1.0), skinIsDark(t));
		x += 14;
		painter.setFont(bodyFont);
		painter.setPen(QColor(t.text));
		painter.setBrush(Qt::NoBrush);
		painter.drawText(QRect(x, first.top(), rect.right() - x, first.height()), Qt::AlignLeft | Qt::AlignVCenter, s.connection);
		x += body.horizontalAdvance(s.connection) + 10;
		painter.setPen(QColor(t.mutedText));
		painter.drawText(QRect(x, first.top(), rect.right() - x, first.height()), Qt::AlignLeft | Qt::AlignVCenter, s.device);
		painter.setFont(factsFont);
		painter.drawText(QRect(rect.left(), first.bottom() + 4, rect.width(), facts.height()), Qt::AlignLeft | Qt::AlignVCenter, s.facts);
		painter.restore();
	}

	// An LED bargraph in its own window: lit segments for the part that is
	// done, dark ones for the rest. The figures are plate print beside it.
	int progressHeight(const QFont&) const override
	{
		return 26;
	}

	void paintProgress(QPainter& painter, const QRect& rect, double fraction, const QString& text, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		const bool dark = skinIsDark(t);
		const QRectF window(rect.left(), rect.center().y() - 9.0, 308.0, 19.0);
		paintWell(painter, window, dark, false);
		const int segments = 30;
		const int done = qBound(0, int(std::lround(segments * fraction)), segments);
		const double pitchX = (window.width() - 12.0) / segments;
		painter.setPen(Qt::NoPen);
		for (int i = 0; i < segments; i++)
		{
			const QRectF segment(window.left() + 6.0 + i * pitchX, window.top() + 5.5, pitchX - 2.0, window.height() - 11.0);
			if (i < done)
			{
				painter.setBrush(withAlpha(RackPalette::SegmentBright(dark), 60));
				painter.drawRect(segment.adjusted(-1.0, -1.0, 1.0, 1.0));
				painter.setBrush(RackPalette::SegmentBright(dark));
			}
			else
				painter.setBrush(withAlpha(RackPalette::SegmentOff(dark), 90));
			painter.drawRect(segment);
		}
		painter.setFont(mono(t, base.pointSizeF()));
		painter.setPen(QColor(t.text));
		painter.setBrush(Qt::NoBrush);
		painter.drawText(QRectF(window.right() + 14.0, rect.top(), rect.right() - window.right() - 14.0, rect.height()),
			Qt::AlignLeft | Qt::AlignVCenter, text);
		painter.restore();
	}

	int chartHeight() const override
	{
		return 262;
	}

	void paintChart(QPainter& painter, const QRect& rect, const BenchChartState& state, const QFont& base, const SkinTokens& t) const override
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		const bool dark = skinIsDark(t);
		const double lift = state.hover;
		const QColor beam = RackPalette::SegmentBright(dark);
		const QColor dim = RackPalette::SegmentDim(dark);
		const QColor danger(QColor(t.danger).lighter(dark ? 100 : 135));

		// The designation strip under the glass is the plate itself.
		const int strip = 22;
		const QRectF glassOuter(rect.left(), rect.top(), rect.width(), rect.height() - strip);
		paintWell(painter, glassOuter, dark, true);

		painter.setFont(engraving(t, qMax(8.0, base.pointSizeF() - 2.0)));
		RackSkinDetail::engraveText(painter, QRectF(rect.left() + 4, rect.bottom() - strip + 3, rect.width() - 8, strip - 2),
			Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("BUFFER TIME MONITOR"), QColor(t.mutedText), dark);
		RackSkinDetail::engraveText(painter, QRectF(rect.left() + 4, rect.bottom() - strip + 3, rect.width() - 8, strip - 2),
			Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("MS / S"), QColor(t.mutedText), dark);

		const QFont axisFont = mono(t, base.pointSizeF() - 1.5);
		const QFontMetrics axisFm(axisFont);
		const BenchPlot plot = plotFor(glassOuter.adjusted(46.0, 18.0, -18.0, -28.0), state);
		const double step = chartStepMs(plot.topMs);
		const double limitY = std::lround(plot.yOfMs(state.budgetMs)) + 0.5;
		const QPolygonF points = tracePoints(plot, state);
		const bool anyOver = !overRuns(state).isEmpty();

		// The glass warms a little under the pointer: the phosphor preheats.
		if (lift > 0.0)
			painter.fillRect(plot.plot, withAlpha(beam, qRound(7 * lift)));

		if (anyOver)
		{
			// The over zone: the band above the limit burns.
			QLinearGradient zone(QPointF(0.0, plot.plot.top()), QPointF(0.0, limitY));
			zone.setColorAt(0.0, withAlpha(danger, 20));
			zone.setColorAt(1.0, withAlpha(danger, 58));
			painter.fillRect(QRectF(plot.plot.left(), plot.plot.top(), plot.plot.width(), limitY - plot.plot.top()), zone);
		}

		// Graticule: crisp 1px in the scope's own ink, never the plate's.
		painter.setRenderHint(QPainter::Antialiasing, false);
		painter.setFont(axisFont);
		const QColor grid = withAlpha(RackPalette::SegmentOff(dark), 105);
		for (double ms = 0.0; ms <= plot.topMs + 0.001; ms += step)
		{
			const int y = int(std::lround(plot.yOfMs(ms)));
			const bool inZone = anyOver && y < limitY - 1.0;
			painter.setPen(QPen(inZone ? withAlpha(danger, 120) : grid, 1));
			painter.drawLine(int(plot.plot.left()), y, int(plot.plot.right()), y);
			painter.setPen(inZone ? danger : dim);
			painter.drawText(QRect(int(glassOuter.left()) + 6, y - 9, 34, 18), Qt::AlignRight | Qt::AlignVCenter, axisNumber(ms));
		}
		for (double second = 0.0; second <= plot.seconds + 0.001; second += 5.0)
		{
			const int x = int(std::lround(plot.xOfSecond(second)));
			painter.setPen(QPen(grid, 1));
			painter.drawLine(x, int(plot.plot.top()), x, int(plot.plot.bottom()));
			if (std::fmod(second, 10.0) != 0.0)
				continue;
			const QString label = axisNumber(second);
			const int width = axisFm.horizontalAdvance(label);
			const int left = qBound(int(plot.plot.left()), x - width / 2, int(plot.plot.right()) - width);
			painter.setPen(dim);
			painter.drawText(QRect(left, int(plot.plot.bottom()) + 5, width + 2, 16), Qt::AlignLeft | Qt::AlignVCenter, label);
		}

		// The limit: a brighter graticule line with hash ticks and its figure.
		painter.setPen(QPen(withAlpha(beam, 190), 1));
		painter.drawLine(QPointF(plot.plot.left(), limitY), QPointF(plot.plot.right(), limitY));
		for (double x = plot.plot.left(); x <= plot.plot.right(); x += plot.plot.width() / 30.0)
			painter.drawLine(QPointF(std::lround(x), limitY - 2.5), QPointF(std::lround(x), limitY + 2.5));
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.setPen(beam);
		painter.drawText(QRectF(plot.plot.left(), limitY - axisFm.height() - 4.0, plot.plot.width() - 3.0, axisFm.height()),
			Qt::AlignRight | Qt::AlignVCenter, state.limitLabel);

		if (points.size() >= 2)
		{
			// Afterglow under the beam.
			QPainterPath under;
			under.moveTo(points.first().x(), plot.plot.bottom());
			for (const QPointF& point : points)
				under.lineTo(point);
			under.lineTo(points.last().x(), plot.plot.bottom());
			under.closeSubpath();
			painter.save();
			painter.setClipRect(QRectF(plot.plot.left(), limitY, plot.plot.width(), plot.plot.bottom() - limitY));
			painter.fillPath(under, withAlpha(beam, qRound(20 + 10 * lift)));
			painter.restore();

			painter.save();
			painter.setClipRect(QRectF(plot.plot.left() - 4, limitY, plot.plot.width() + 8, plot.plot.bottom() - limitY + 4));
			strokeBeam(painter, points, beam, lift, false);
			painter.restore();
			painter.save();
			painter.setClipRect(QRectF(plot.plot.left() - 4, plot.plot.top() - 4, plot.plot.width() + 8, limitY - plot.plot.top() + 4));
			strokeBeam(painter, points, anyOver ? danger : beam, lift, anyOver);
			painter.restore();

			if (state.running)
			{
				// The writing spot of the beam.
				const QPointF spot = points.last();
				painter.setPen(Qt::NoPen);
				painter.setBrush(withAlpha(beam, 60));
				painter.drawEllipse(spot, 6.0, 6.0);
				painter.setBrush(QColor(236, 255, 244));
				painter.drawEllipse(spot, 2.2, 2.2);
			}
		}
		painter.restore();
	}

	int readoutsHeight(int, int count, const QFont& base) const override
	{
		if (count <= 0)
			return 0;
		const SkinTokens& t = DeviceSkinPainter::activeTokens();
		return QFontMetrics(sans(t, base.pointSizeF() - 0.5)).height() + 5 + wellHeight(base, t) + 2;
	}

	void paintReadouts(QPainter& painter, const QRect& rect, const QVector<BenchReadout>& readouts, const QFont& base, const SkinTokens& t) const override
	{
		if (readouts.isEmpty())
			return;
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing, true);
		const bool dark = skinIsDark(t);
		const QFont captionFont = sans(t, base.pointSizeF() - 0.5);
		const QFont valueFont = mono(t, base.pointSizeF() + 5.0, QFont::DemiBold);
		const QFont unitFont = mono(t, base.pointSizeF() - 0.5);
		const QFontMetrics captionFm(captionFont);
		const QFontMetrics valueFm(valueFont);
		const QFontMetrics unitFm(unitFont);
		const QVector<QRect> cells = readoutCells(rect, readouts, 10);
		const int well = wellHeight(base, t);

		for (int i = 0; i < readouts.size(); i++)
		{
			const BenchReadout& r = readouts[i];
			const int left = cells[i].left();
			const int width = cells[i].width();
			int y = rect.top();

			painter.setFont(captionFont);
			RackSkinDetail::engraveText(painter, QRectF(left + 2, y, width - 4, captionFm.height()), Qt::AlignLeft | Qt::AlignVCenter,
				captionFm.elidedText(r.label, Qt::ElideRight, width - 4), QColor(t.text), dark);
			y += captionFm.height() + 5;

			const QRectF wellRect(left, y, width, well);
			paintWell(painter, wellRect, dark, false);
			const QColor lit = RackPalette::SegmentBright(dark);
			const QColor dim = RackPalette::SegmentDim(dark);
			const int baseline = int(wellRect.top()) + (well - valueFm.height()) / 2 + valueFm.ascent();
			// Right aligned, as a counter is: the units keep their place and
			// the digits grow to the left. A second figure sits at the left
			// end of the same window in the dim segments.
			const int unitLeft = int(wellRect.right()) - 9 - unitFm.horizontalAdvance(r.unit);
			painter.setFont(unitFont);
			painter.setPen(dim);
			painter.drawText(QPoint(unitLeft, baseline), r.unit);
			const int valueLeft = unitLeft - 6 - valueFm.horizontalAdvance(r.value);
			if (!r.extra.isEmpty())
				painter.drawText(QPoint(int(wellRect.left()) + 9, baseline),
					unitFm.elidedText(r.extra, Qt::ElideRight, valueLeft - 10 - (int(wellRect.left()) + 9)));
			painter.setFont(valueFont);
			painter.setPen(withAlpha(lit, 70));
			painter.drawText(QPoint(valueLeft, baseline + 1), r.value);
			painter.setPen(lit);
			painter.drawText(QPoint(valueLeft, baseline), r.value);
		}
		painter.restore();
	}

private:
	static int wellHeight(const QFont& base, const SkinTokens& t)
	{
		return QFontMetrics(mono(t, base.pointSizeF() + 5.0, QFont::DemiBold)).height() + 12;
	}
};
}

const BenchSkinPainter* rackBenchSkinPainter()
{
	static RackBenchSkin painter;
	return &painter;
}
