/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <memory>

#include <QPixmap>
#include <QPolygonF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QTransform>
#include <QVector>
#include <QWidget>

#include "Editor/analysis/AnalysisMetric.h"
#include "Editor/analysis/AnalysisResponse.h"
#include "Editor/analysis/ResponseCurveBuilder.h"

class QVariantAnimation;
struct AnalysisGraphState;

// The analysis dock's response graph. Owns the data (the analyzer's complex
// response for the whole config), the choice of metric, the axis fit, the
// cursor tracking and the hover animation; every pixel belongs to the active
// skin through ISkin::paintAnalysisGraph.
//
// The response is held as a shared snapshot, so switching metric re-derives the
// curve from numbers already in hand - no FilterEngine run, no FFT, and nothing
// that has to wait on the analysis thread.
//
// The picture is painted in two parts (AnalysisGraphState::Layer). While the
// pointer is over the graph the resting part - ground, grid, labels, the
// response trace - is kept as an image, and a pointer move paints that image
// and then the pointer's own marks over it. The trace is the expensive part (a
// skin strokes it several times for its glow), and drawing it again on every
// move is what made the readout trail the pointer.
class EqGraphView : public QWidget
{
	Q_OBJECT

public:
	explicit EqGraphView(QWidget* parent = nullptr);

	void setResponse(const std::shared_ptr<const AnalysisResponse>& response, const QString& channel);
	void setChannel(const QString& channel);
	void setMetric(AnalysisMetric metric);
	AnalysisMetric metric() const;
	void setIncludeLatency(bool include);
	bool includeLatency() const;
	const QString& channel() const;
	QSize sizeHint() const override;

	// Skin gallery hook: a deterministic cursor readout without a real
	// pointer (hover pinned at 1, cursor at the given plot-relative ratio).
	void setPreviewCursor(double xRatio);

	// Keeps an image of the resting part for the picture as it stands now, at
	// the place and scale of the last paint. Returns whether the next paint can
	// use one. The pointer handlers call this, so the image is made when the
	// pointer arrives and not on every analysis result; public for the gate.
	bool prepareRestingLayer();

	// Gate hooks (Editor --analysis-pointer-test). How many times the resting
	// part has been drawn into an image, and how long the last drawing of it
	// took, alone or within a whole picture; a pointer move must not raise the
	// count. Switching the layered painting off draws every frame in one pass,
	// which is the picture the layered one is compared with.
	int restingPaintCount() const;
	double lastRestingPaintMs() const;
	void setLayeredPainting(bool layered);

protected:
	void paintEvent(QPaintEvent*) override;
	void resizeEvent(QResizeEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void enterEvent(QEnterEvent* event) override;
	void leaveEvent(QEvent* event) override;
	void changeEvent(QEvent* event) override;

private:
	// One kept image of the resting part. It lies on whole device pixels and is
	// drawn with the transform the widget's own painter had, so a fractional
	// display scale gives the pixels a direct paint would.
	struct RestingLayer
	{
		quint64 generation = 0;
		QTransform deviceTransform;
		QRect deviceRect;
		double hover = 0.0;
		QPixmap pixmap;
	};

	QRectF plotRect() const;
	AnalysisCurveRequest curveRequest(const QRectF& graphRect) const;
	void rebuildCurve(const QRectF& graphRect);
	void animateHover(double target, int duration);
	AnalysisGraphState graphState(const QRectF& graphRect) const;
	int findRestingLayer(const QTransform& deviceTransform, const QRect& deviceRect) const;
	bool hoverMoving() const;
	void restingChanged();

	std::shared_ptr<const AnalysisResponse> currentResponse = std::make_shared<AnalysisResponse>();
	QString currentChannel = QStringLiteral("All");
	AnalysisMetric currentMetric = AnalysisMetric::MagnitudeDb;
	bool currentIncludeLatency = false;

	// Cached curve geometry. Rebuilt only when the response, the metric, the
	// latency choice or the widget dimensions change; skin or channel-label
	// changes reuse the cache. Nothing here is computed in paintEvent.
	bool curveDirty = true;
	QSize cachedSize;
	QRectF cachedGraphRect;
	AnalysisCurve cachedCurve;
	QVector<QPolygonF> cachedSegments;
	double cachedZeroY = 0.0;
	bool cachedZeroVisible = false;

	// The kept resting images, most recently used first; they differ in the
	// hover value. restingGeneration counts every other change to what the
	// resting part shows, and an image of an older generation is never drawn.
	// paintTransform is the mapping the last paint had, which is where the next
	// image is laid. restingBuild is set while an image is being drawn: the
	// paint event that arrives then paints the resting part alone.
	QVector<RestingLayer> restingLayers;
	quint64 restingGeneration = 1;
	QTransform paintTransform;
	bool paintTransformKnown = false;
	bool restingBuild = false;
	int restingPaints = 0;
	double restingPaintMs = 0.0;
	bool layeredPainting = true;

	bool cursorValid = false;
	QPointF cursorPos;
	double previewCursorRatio = -1.0;
	double hoverValue = 0.0;
	QVariantAnimation* hoverAnimation = nullptr;
};
