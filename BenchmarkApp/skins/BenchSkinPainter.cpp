/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchSkinPainter.h"

#include <algorithm>
#include <cmath>

#include "Editor/skins/shared/SkinPaint.h"

const BenchSkinPainter* studioBenchSkinPainter();
const BenchSkinPainter* minimalBenchSkinPainter();
const BenchSkinPainter* flatBenchSkinPainter();
const BenchSkinPainter* rackBenchSkinPainter();
const BenchSkinPainter* matrixBenchSkinPainter();

const BenchSkinPainter* BenchSkinPainter::forSkin(const QString& skinId)
{
	const QString id = SkinThemeData::resolveId(skinId);
	if (id == QStringLiteral("minimal"))
		return minimalBenchSkinPainter();
	if (id == QStringLiteral("flat"))
		return flatBenchSkinPainter();
	if (id == QStringLiteral("rack"))
		return rackBenchSkinPainter();
	if (id == QStringLiteral("matrix"))
		return matrixBenchSkinPainter();
	return studioBenchSkinPainter();
}

namespace
{
const BenchSkinPainter*& activePainter()
{
	static const BenchSkinPainter* painter = BenchSkinPainter::forSkin(QStringLiteral("studio"));
	return painter;
}
}

void BenchSkinPainter::setActiveTheme(const QString& skinId, bool dark)
{
	DeviceSkinPainter::setActiveTheme(skinId, dark);
	activePainter() = forSkin(skinId);
}

void BenchSkinPainter::setHeritageTheme()
{
	// The plain forms of the flat skin (a card, a line, ordinary type) in
	// the classic light colours: nothing in them belongs to a skin's own
	// instrument.
	DeviceSkinPainter::setHeritageTheme();
	activePainter() = flatBenchSkinPainter();
}

const BenchSkinPainter* BenchSkinPainter::active()
{
	return activePainter();
}

void BenchSkinPainter::paintGround(QPainter& painter, const QRect& rect, const SkinTokens& tokens) const
{
	painter.fillRect(rect, QColor(tokens.background));
}

int BenchSkinPainter::subjectHeight(const QFont& base) const
{
	return QFontMetrics(base).height() * 2 + 10;
}

int BenchSkinPainter::subjectWidth(const BenchSubject& subject, const QFont& base, const SkinTokens&) const
{
	QFont lead = base;
	lead.setWeight(QFont::DemiBold);
	const int first = QFontMetrics(lead).horizontalAdvance(subject.config + QStringLiteral("    ") + subject.connection)
		+ QFontMetrics(base).horizontalAdvance(QStringLiteral("  ") + subject.device);
	return qMax(first, QFontMetrics(base).horizontalAdvance(subject.facts)) + 4;
}

void BenchSkinPainter::paintSubject(QPainter& painter, const QRect& rect, const BenchSubject& subject, const QFont& base, const SkinTokens& tokens) const
{
	painter.save();
	QFont lead = base;
	lead.setWeight(QFont::DemiBold);
	const QFontMetrics leadFm(lead);
	const QFontMetrics fm(base);
	painter.setFont(lead);
	painter.setPen(QColor(tokens.text));
	const QString first = subject.config + QStringLiteral("    ") + subject.connection;
	painter.drawText(QRect(rect.left(), rect.top(), rect.width(), leadFm.height()), Qt::AlignLeft | Qt::AlignVCenter, first);
	painter.setFont(base);
	painter.setPen(QColor(tokens.mutedText));
	painter.drawText(QRect(rect.left() + leadFm.horizontalAdvance(first), rect.top(), rect.width(), leadFm.height()),
		Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("  ") + subject.device);
	painter.drawText(QRect(rect.left(), rect.top() + leadFm.height() + 4, rect.width(), fm.height()),
		Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(subject.facts, Qt::ElideRight, rect.width()));
	painter.restore();
}

int BenchSkinPainter::progressHeight(const QFont& base) const
{
	return QFontMetrics(base).height() + 8;
}

void BenchSkinPainter::paintProgress(QPainter& painter, const QRect& rect, double fraction, const QString& text, const QFont& base, const SkinTokens& tokens) const
{
	painter.save();
	const QRect track(rect.left(), rect.center().y() - 3, 260, 6);
	painter.fillRect(track, QColor(tokens.border));
	painter.fillRect(QRect(track.left(), track.top(), int(track.width() * qBound(0.0, fraction, 1.0)), track.height()), QColor(tokens.accent));
	painter.setFont(base);
	painter.setPen(QColor(tokens.text));
	painter.drawText(QRect(track.right() + 14, rect.top(), rect.right() - track.right() - 14, rect.height()), Qt::AlignLeft | Qt::AlignVCenter, text);
	painter.restore();
}

void BenchSkinPainter::paintChart(QPainter& painter, const QRect& rect, const BenchChartState& state, const QFont& base, const SkinTokens& tokens) const
{
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing, true);
	painter.fillRect(rect, QColor(tokens.card));
	const BenchPlot plot = plotFor(QRectF(rect).adjusted(40, 24, -12, -24), state);
	painter.setPen(QPen(QColor(tokens.border), 1));
	painter.drawRect(plot.plot);
	const double limitY = plot.yOfMs(state.budgetMs);
	painter.setPen(QPen(QColor(tokens.mutedText), 1));
	painter.drawLine(QPointF(plot.plot.left(), limitY), QPointF(plot.plot.right(), limitY));
	painter.setFont(base);
	painter.drawText(QRectF(plot.plot.left(), rect.top() + 2, plot.plot.width(), 20), Qt::AlignLeft | Qt::AlignVCenter, state.caption);
	painter.setPen(QPen(QColor(tokens.accent), 1.5));
	painter.drawPolyline(tracePoints(plot, state));
	painter.restore();
}

int BenchSkinPainter::readoutsHeight(int, int, const QFont& base) const
{
	return QFontMetrics(base).height() * 3 + 24;
}

void BenchSkinPainter::paintReadouts(QPainter& painter, const QRect& rect, const QVector<BenchReadout>& readouts, const QFont& base, const SkinTokens& tokens) const
{
	if (readouts.isEmpty())
		return;
	painter.save();
	const int cell = rect.width() / readouts.size();
	const QFontMetrics fm(base);
	for (int i = 0; i < readouts.size(); i++)
	{
		const QRect r(rect.left() + i * cell, rect.top(), cell, rect.height());
		painter.setFont(base);
		painter.setPen(QColor(tokens.mutedText));
		painter.drawText(QRect(r.left(), r.top(), r.width(), fm.height()), Qt::AlignLeft, readouts[i].label);
		painter.setPen(QColor(tokens.text));
		painter.drawText(QRect(r.left(), r.top() + fm.height() + 4, r.width(), fm.height()), Qt::AlignLeft,
			readouts[i].value + QStringLiteral(" ") + readouts[i].unit);
	}
	painter.restore();
}

double BenchSkinPainter::chartTopMs(const BenchChartState& state)
{
	double slowest = 0.0;
	for (float ms : state.slotMs)
		slowest = qMax(slowest, double(ms));
	const double need = qMax(state.budgetMs * 1.25, slowest * 1.12);
	const double step = chartStepMs(need);
	return std::ceil(need / step) * step;
}

double BenchSkinPainter::chartStepMs(double topMs)
{
	static const double steps[] = { 0.5, 1.0, 2.0, 2.5, 5.0, 10.0, 20.0, 25.0, 50.0, 100.0 };
	for (double step : steps)
	{
		if (topMs / step <= 5.0)
			return step;
	}
	return 200.0;
}

BenchPlot BenchSkinPainter::plotFor(const QRectF& plot, const BenchChartState& state)
{
	BenchPlot result;
	result.plot = plot;
	result.topMs = chartTopMs(state);
	result.seconds = state.seconds;
	result.slotCount = state.slotCount;
	return result;
}

QPolygonF BenchSkinPainter::tracePoints(const BenchPlot& plot, const BenchChartState& state)
{
	QPolygonF points;
	points.reserve(state.slotMs.size());
	for (int i = 0; i < state.slotMs.size(); i++)
		points.append(QPointF(plot.xOfSlot(i), plot.yOfMs(state.slotMs[i])));
	return points;
}

QVector<QPair<int, int>> BenchSkinPainter::overRuns(const BenchChartState& state)
{
	QVector<QPair<int, int>> runs;
	int first = -1;
	for (int i = 0; i < state.slotMs.size(); i++)
	{
		const bool over = state.slotMs[i] > state.budgetMs;
		if (over && first < 0)
			first = i;
		if (!over && first >= 0)
		{
			runs.append(qMakePair(first, i - 1));
			first = -1;
		}
	}
	if (first >= 0)
		runs.append(qMakePair(first, int(state.slotMs.size()) - 1));
	return runs;
}

QString BenchSkinPainter::axisNumber(double value)
{
	if (std::abs(value - std::round(value)) < 0.001)
		return QString::number(int(std::round(value)));
	return QString::number(value, 'f', 1);
}

QVector<QRect> BenchSkinPainter::readoutCells(const QRect& rect, const QVector<BenchReadout>& readouts, int gap)
{
	QVector<QRect> cells;
	if (readouts.isEmpty())
		return cells;
	double total = 0.0;
	for (const BenchReadout& readout : readouts)
		total += readout.extra.isEmpty() ? 1.0 : 1.8;
	const double unit = (rect.width() - gap * (readouts.size() - 1)) / total;
	double x = rect.left();
	for (const BenchReadout& readout : readouts)
	{
		const double width = unit * (readout.extra.isEmpty() ? 1.0 : 1.8);
		const int left = int(std::lround(x));
		cells.append(QRect(left, rect.top(), int(std::lround(x + width)) - left, rect.height()));
		x += width + gap;
	}
	return cells;
}
