/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Form layer of the benchmark window. The parts Device Selector already has
	(buttons, the disclosure, the panel that carries sentences) are painted by
	the active DeviceSkinPainter; this painter adds the parts only this window
	has: the ground, the subject strip, the block time chart and the readouts.

	One painter per skin, resolved by id through forSkin(). The widgets own
	input and state; painting is a pure function of state + tokens.
*/

#pragma once

#include <QPainter>
#include <QPainterPath>
#include <QRect>

#include "BenchmarkApp/BenchModel.h"
#include "Editor/skins/SkinThemeData.h"

// Where the chart's data lives inside its widget, and how values map to it.
// Skins choose the plot rectangle; the mapping is shared so that every skin
// shows the same measurement.
struct BenchPlot
{
	QRectF plot;
	double topMs = 12.0;
	double seconds = 30.0;
	int slotCount = 300;

	double xOfSlot(double slot) const { return plot.left() + plot.width() * (slot / qMax(1, slotCount - 1)); }
	double xOfSecond(double second) const { return plot.left() + plot.width() * (second / seconds); }
	double yOfMs(double ms) const { return plot.bottom() - plot.height() * qBound(0.0, ms / topMs, 1.0); }
};

class BenchSkinPainter
{
public:
	virtual ~BenchSkinPainter() = default;

	static const BenchSkinPainter* forSkin(const QString& skinId);
	static void setActiveTheme(const QString& skinId, bool dark);
	// The Editor's Legacy editor look: neutral forms in classic light colours
	// instead of a skin instrument, as Device Selector does.
	static void setHeritageTheme();
	static const BenchSkinPainter* active();

	// The window's own margins and the gap between its parts.
	virtual QMargins windowMargins() const { return QMargins(18, 16, 18, 16); }
	virtual int partGap() const { return 12; }
	// Everything behind the parts.
	virtual void paintGround(QPainter& painter, const QRect& rect, const SkinTokens& tokens) const;

	// The subject strip: what is measured. The Measure button sits after it.
	virtual int subjectHeight(const QFont& base) const;
	// The width the strip's text needs, so the button can follow it.
	virtual int subjectWidth(const BenchSubject& subject, const QFont& base, const SkinTokens& tokens) const;
	virtual void paintSubject(QPainter& painter, const QRect& rect, const BenchSubject& subject, const QFont& base, const SkinTokens& tokens) const;

	// While measuring: how far the run is, as a bar with its figures after it.
	virtual int progressHeight(const QFont& base) const;
	virtual void paintProgress(QPainter& painter, const QRect& rect, double fraction, const QString& text, const QFont& base, const SkinTokens& tokens) const;

	virtual int chartHeight() const { return 236; }
	virtual void paintChart(QPainter& painter, const QRect& rect, const BenchChartState& state, const QFont& base, const SkinTokens& tokens) const;

	virtual int readoutsHeight(int width, int count, const QFont& base) const;
	virtual void paintReadouts(QPainter& painter, const QRect& rect, const QVector<BenchReadout>& readouts, const QFont& base, const SkinTokens& tokens) const;

	// Shared geometry and data helpers for the skins.

	// The top of the value axis: above the limit and above the slowest block.
	static double chartTopMs(const BenchChartState& state);
	// Axis steps that give three to five lines under top.
	static double chartStepMs(double topMs);
	static BenchPlot plotFor(const QRectF& plot, const BenchChartState& state);
	// The measured slots as a polyline. Empty while nothing was measured.
	static QPolygonF tracePoints(const BenchPlot& plot, const BenchChartState& state);
	// Runs of consecutive slots above the limit, as [first, last] slot pairs.
	static QVector<QPair<int, int>> overRuns(const BenchChartState& state);
	static QString axisNumber(double value);
	// The readouts' cells across rect, gap apart. A readout that carries a
	// second figure gets a wider cell, so neither figure is cut.
	static QVector<QRect> readoutCells(const QRect& rect, const QVector<BenchReadout>& readouts, int gap);
};
