/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EqGraphView.h"

#include <algorithm>
#include <cmath>

#include <QElapsedTimer>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QVariantAnimation>

#include "platform/qt/MotionPreference.h"

#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"

namespace
{
constexpr double MinHz = 20.0;

// The resting images kept at once: one per end of the hover fade.
constexpr int MaxRestingLayers = 2;

// The hover fade redraws the resting part on every step. A picture that takes
// longer than a thirtieth of a second to draw cannot follow the fade: each
// step would hold the pointer's marks back by a whole drawing, which is the
// lag the kept image removes. Such a picture lands on the fade's end value in
// one drawing.
constexpr double HoverFadeBudgetMs = 33.0;

// Decade markers plus the two ends. Any tick above the graph's upper limit is
// dropped rather than crowded against the right edge, which is what happens at
// sample rates whose Nyquist falls below 20 kHz.
const double FrequencyTicks[] = {20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0};

QString hzLabel(double hz)
{
	if (hz >= 1000.0)
		return QStringLiteral("%1k").arg(hz / 1000.0, 0, 'g', 3);
	return QString::number(hz, 'g', 3);
}
}

EqGraphView::EqGraphView(QWidget* parent)
	: QWidget(parent)
{
	setMinimumHeight(130);
	setObjectName(QStringLiteral("EqGraphView"));
	// The cursor readout follows the pointer without a button held.
	setMouseTracking(true);
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) {
		restingChanged();
		update();
	});
}

void EqGraphView::setResponse(const std::shared_ptr<const AnalysisResponse>& response, const QString& channel)
{
	currentResponse = response ? response : std::make_shared<AnalysisResponse>();
	currentChannel = channel.isEmpty() ? QStringLiteral("All") : channel;
	curveDirty = true;
	restingChanged();
	update();
}

void EqGraphView::setChannel(const QString& channel)
{
	// Only the label changes; the cached curve geometry stays valid.
	currentChannel = channel;
	restingChanged();
	update();
}

void EqGraphView::setMetric(AnalysisMetric metric)
{
	if (currentMetric == metric)
		return;
	// Re-derived from the response already in hand. Deliberately does not touch
	// the analysis thread: a metric change is a display choice, not a new
	// measurement.
	currentMetric = metric;
	curveDirty = true;
	restingChanged();
	update();
}

AnalysisMetric EqGraphView::metric() const
{
	return currentMetric;
}

void EqGraphView::setIncludeLatency(bool include)
{
	if (currentIncludeLatency == include)
		return;
	currentIncludeLatency = include;
	curveDirty = true;
	restingChanged();
	update();
}

bool EqGraphView::includeLatency() const
{
	return currentIncludeLatency;
}

void EqGraphView::resizeEvent(QResizeEvent* event)
{
	QWidget::resizeEvent(event);
	curveDirty = true;
	restingChanged();
}

void EqGraphView::changeEvent(QEvent* event)
{
	// The resting part prints with the widget's font and palette and carries
	// translated captions; a kept image of it is stale after any of these.
	switch (event->type())
	{
	case QEvent::FontChange:
	case QEvent::PaletteChange:
	case QEvent::StyleChange:
	case QEvent::LanguageChange:
	case QEvent::LayoutDirectionChange:
	case QEvent::EnabledChange:
		restingChanged();
		break;
	default:
		break;
	}
	QWidget::changeEvent(event);
}

const QString& EqGraphView::channel() const
{
	return currentChannel;
}

QSize EqGraphView::sizeHint() const
{
	// Keeps the analysis dock's default height modest; the graph auto-fits its
	// data, so users who want a taller view can simply drag the dock splitter.
	return QSize(960, 190);
}

void EqGraphView::setPreviewCursor(double xRatio)
{
	previewCursorRatio = xRatio;
	hoverValue = 1.0;
	update();
}

int EqGraphView::restingPaintCount() const
{
	return restingPaints;
}

double EqGraphView::lastRestingPaintMs() const
{
	return restingPaintMs;
}

void EqGraphView::setLayeredPainting(bool layered)
{
	if (layeredPainting == layered)
		return;
	layeredPainting = layered;
	restingLayers.clear();
	update();
}

void EqGraphView::restingChanged()
{
	restingGeneration++;
}

QRectF EqGraphView::plotRect() const
{
	return QRectF(rect()).adjusted(18, 16, -18, -28);
}

AnalysisCurveRequest EqGraphView::curveRequest(const QRectF& graphRect) const
{
	AnalysisCurveRequest request;
	request.metric = currentMetric;
	request.includeLatency = currentIncludeLatency;
	// One column per pixel, both ends included - the same set of x positions
	// the graph has always sampled.
	request.columnCount = static_cast<int>(graphRect.right()) - static_cast<int>(graphRect.left()) + 1;
	request.minHz = MinHz;
	request.maxHz = analysisUpperFrequency(*currentResponse);
	return request;
}

void EqGraphView::mouseMoveEvent(QMouseEvent* event)
{
	const QRectF graphRect = plotRect();
	cursorValid = graphRect.contains(event->position());
	cursorPos = event->position();
	prepareRestingLayer();
	update();
	QWidget::mouseMoveEvent(event);
}

void EqGraphView::enterEvent(QEnterEvent* event)
{
	animateHover(1.0, 150);
	QWidget::enterEvent(event);
}

void EqGraphView::leaveEvent(QEvent* event)
{
	cursorValid = false;
	animateHover(0.0, 110);
	QWidget::leaveEvent(event);
}

void EqGraphView::animateHover(double target, int duration)
{
	if (restingPaintMs > HoverFadeBudgetMs)
	{
		if (hoverAnimation != nullptr)
			hoverAnimation->stop();
		hoverValue = target;
		// Arriving: the moves that follow need the image. Leaving: nothing
		// follows, and the one drawing the paint does is enough.
		if (target > 0.0)
			prepareRestingLayer();
		update();
		return;
	}
	if (hoverAnimation == nullptr)
	{
		hoverAnimation = new QVariantAnimation(this);
		hoverAnimation->setEasingCurve(QEasingCurve::OutCubic);
		connect(hoverAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
			hoverValue = value.toDouble();
			update();
		});
	}
	// Interruptible: retarget from the current value.
	hoverAnimation->stop();
	hoverAnimation->setDuration(MotionPreference::duration(duration));
	hoverAnimation->setStartValue(hoverValue);
	hoverAnimation->setEndValue(target);
	hoverAnimation->start();
}

void EqGraphView::rebuildCurve(const QRectF& graphRect)
{
	const AnalysisCurveRequest request = curveRequest(graphRect);
	cachedCurve = buildAnalysisCurve(*currentResponse, request);
	cachedSegments = buildCurveSegments(cachedCurve.values, graphRect,
		cachedCurve.minimum, cachedCurve.maximum);
	cachedZeroY = analysisValueToY(graphRect, 0.0, cachedCurve.minimum, cachedCurve.maximum);
	cachedZeroVisible = cachedCurve.minimum <= 0.0 && cachedCurve.maximum >= 0.0;

	cachedSize = size();
	cachedGraphRect = graphRect;
	curveDirty = false;
	restingChanged();
}

AnalysisGraphState EqGraphView::graphState(const QRectF& graphRect) const
{
	const AnalysisCurveRequest request = curveRequest(graphRect);

	AnalysisGraphState state;
	state.rect = rect();
	state.plotRect = graphRect;
	state.metric = cachedCurve.metric;
	state.curves = cachedSegments;
	state.zeroY = cachedZeroY;
	state.zeroVisible = cachedZeroVisible;
	state.minimum = cachedCurve.minimum;
	state.maximum = cachedCurve.maximum;
	state.unit = cachedCurve.unit;
	state.clipping = cachedCurve.clipping;
	state.hover = hoverValue;
	state.topValueText = cachedCurve.topLabel;
	state.bottomValueText = cachedCurve.bottomLabel;
	state.spanValueText = cachedCurve.spanText;
	state.leftFooterText = analysisFrequencyCaption(request.minHz);
	state.rightFooterText = analysisFrequencyCaption(request.maxHz);
	state.channelText = currentResponse->sampleRate == 0
		? currentChannel
		: QStringLiteral("%1 - %2 Hz").arg(currentChannel).arg(currentResponse->sampleRate);
	if (currentResponse->frozenDynamicResponse)
		state.channelText += tr(" · frozen Velvet snapshot");

	for (double hz : FrequencyTicks)
	{
		if (hz > request.maxHz)
			continue;
		const double t = std::log(hz / request.minHz) / std::log(request.maxHz / request.minHz);
		AnalysisGraphState::GridLine line;
		line.pos = graphRect.left() + graphRect.width() * t;
		line.label = hzLabel(hz);
		line.major = hz == 100.0 || hz == 1000.0 || hz == 10000.0;
		state.vertical.append(line);
	}
	for (const AnalysisCurveTick& tick : cachedCurve.ticks)
	{
		AnalysisGraphState::GridLine line;
		line.pos = analysisValueToY(graphRect, tick.value, cachedCurve.minimum, cachedCurve.maximum);
		line.label = tick.label;
		line.major = tick.major;
		state.horizontal.append(line);
	}

	// Cursor readout: a live pointer, or the gallery's pinned preview.
	double cursorX = -1.0;
	if (previewCursorRatio >= 0.0)
		cursorX = graphRect.left() + graphRect.width() * previewCursorRatio;
	else if (cursorValid)
		cursorX = qBound(graphRect.left(), cursorPos.x(), graphRect.right());
	if (cursorX >= graphRect.left() && !cachedCurve.values.isEmpty())
	{
		const int index = qBound(0, static_cast<int>(cursorX - graphRect.left()), cachedCurve.values.size() - 1);
		const double value = cachedCurve.values[index];
		const double t = graphRect.width() <= 0.0 ? 0.0 : (cursorX - graphRect.left()) / graphRect.width();
		const double hz = request.minHz * std::pow(request.maxHz / request.minHz, t);
		// A column the metric has no value for gets a crosshair and a frequency
		// but no reading, rather than a plausible-looking number.
		state.cursorValid = true;
		state.cursor = QPointF(cursorX,
			analysisValueToY(graphRect, value, cachedCurve.minimum, cachedCurve.maximum));
		state.curveYAtCursor = state.cursor.y();
		if (std::isfinite(value))
		{
			state.cursorText = QStringLiteral("%1  %2")
				.arg(hz >= 1000.0
						? QStringLiteral("%1 kHz").arg(hz / 1000.0, 0, 'f', 2)
						: QStringLiteral("%1 Hz").arg(hz, 0, 'f', 0),
					cachedCurve.formatValue(value));
		}
	}
	state.hasReading = state.metric == AnalysisMetric::MagnitudeDb || !state.cursorText.isEmpty();
	return state;
}

bool EqGraphView::hoverMoving() const
{
	return hoverAnimation != nullptr && hoverAnimation->state() == QAbstractAnimation::Running;
}

int EqGraphView::findRestingLayer(const QTransform& deviceTransform, const QRect& deviceRect) const
{
	for (int i = 0; i < restingLayers.size(); i++)
	{
		const RestingLayer& kept = restingLayers.at(i);
		if (kept.generation == restingGeneration && kept.deviceTransform == deviceTransform
			&& kept.deviceRect == deviceRect && kept.hover == hoverValue)
			return i;
	}
	return -1;
}

bool EqGraphView::prepareRestingLayer()
{
	// While the hover value is moving, the resting part differs on every frame
	// and an image of each would only be a copy.
	if (!layeredPainting || !paintTransformKnown || hoverMoving())
		return false;
	const QRectF graphRect = plotRect();
	if (graphRect.width() < 2 || graphRect.height() < 2)
		return false;
	// Before the lookup: a pending rebuild starts a new generation.
	if (curveDirty || cachedSize != size() || cachedGraphRect != graphRect)
		rebuildCurve(graphRect);

	const QRect deviceRect = paintTransform.mapRect(QRectF(rect())).toAlignedRect();
	const int kept = findRestingLayer(paintTransform, deviceRect);
	if (kept >= 0)
	{
		if (kept != 0)
			restingLayers.move(kept, 0);
		return true;
	}

	QElapsedTimer timer;
	timer.start();
	RestingLayer layer;
	layer.generation = restingGeneration;
	layer.deviceTransform = paintTransform;
	layer.deviceRect = deviceRect;
	layer.hover = hoverValue;
	layer.pixmap = QPixmap(deviceRect.size());
	layer.pixmap.fill(Qt::transparent);
	{
		QPainter layerPainter(&layer.pixmap);
		// The widget's own mapping, moved so the image's first pixel is the
		// widget's first device pixel.
		layerPainter.setTransform(paintTransform * QTransform::fromTranslate(-deviceRect.x(), -deviceRect.y()));
		// Drawn the way the window draws it, so the image holds what a direct
		// paint leaves on screen: the parent's ground first, then this widget
		// through its own paint event, whose painter carries the widget's
		// font. A painter opened on the image itself would hand the skin the
		// application's font, and the skin's partly covered edge pixels would
		// be mixed with nothing under them.
		restingBuild = true;
		if (parentWidget() != nullptr && !isWindow())
			parentWidget()->render(&layerPainter, QPoint(), QRegion(geometry()),
				QWidget::DrawWindowBackground | QWidget::DrawChildren);
		else
			render(&layerPainter, QPoint(), QRegion(), QWidget::DrawWindowBackground);
		restingBuild = false;
	}
	restingPaints++;
	restingPaintMs = timer.nsecsElapsed() / 1e6;

	restingLayers.removeIf([this](const RestingLayer& old) {
		return old.generation != restingGeneration;
	});
	restingLayers.prepend(layer);
	while (restingLayers.size() > MaxRestingLayers)
		restingLayers.removeLast();
	return true;
}

void EqGraphView::paintEvent(QPaintEvent*)
{
	QPainter painter(this);

	const QRectF graphRect = plotRect();
	if (graphRect.width() < 2 || graphRect.height() < 2)
		return;

	if (curveDirty || cachedSize != size() || cachedGraphRect != graphRect)
		rebuildCurve(graphRect);

	AnalysisGraphState state = graphState(graphRect);

	if (restingBuild)
	{
		// The resting part knows nothing of the pointer, present or not.
		state.layer = AnalysisGraphState::Layer::Resting;
		state.cursorValid = false;
		state.cursor = QPointF();
		state.curveYAtCursor = 0.0;
		state.cursorText.clear();
		state.hasReading = false;
		SkinManager::instance()->paintAnalysisGraph(painter, state);
		return;
	}

	paintTransform = painter.deviceTransform();
	paintTransformKnown = true;
	const QRect deviceRect = paintTransform.mapRect(QRectF(rect())).toAlignedRect();
	const int kept = layeredPainting && !hoverMoving() ? findRestingLayer(paintTransform, deviceRect) : -1;
	if (kept < 0)
	{
		// No image for this picture: at rest, mid-fade, or just changed. One
		// pass draws all of it, and its time tells the next hover whether
		// the picture can follow a fade.
		QElapsedTimer timer;
		timer.start();
		SkinManager::instance()->paintAnalysisGraph(painter, state);
		restingPaintMs = timer.nsecsElapsed() / 1e6;
		return;
	}

	const RestingLayer& layer = restingLayers.at(kept);
	painter.save();
	// Device pixel onto device pixel: the image already carries the painter's
	// scale and offset.
	painter.setTransform(layer.deviceTransform.inverted());
	painter.drawPixmap(layer.deviceRect.topLeft(), layer.pixmap);
	painter.restore();

	// The pointer part is handed no trace: stroking it again is the cost the
	// kept image exists to avoid.
	state.layer = AnalysisGraphState::Layer::Pointer;
	state.curves.clear();
	SkinManager::instance()->paintAnalysisGraph(painter, state);
}
