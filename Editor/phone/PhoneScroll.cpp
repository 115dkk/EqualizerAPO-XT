/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneScroll.h"

#include "PhoneLayout.h"

#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QScreen>
#include <QScrollBar>
#include <QScrollEvent>
#include <QScroller>
#include <QScrollerProperties>
#include <QSlider>
#include <QTouchEvent>
#include <QWidget>
#include <QWindow>

namespace
{
// Marks the viewports enable() set up, for DoubleTapGuard.
constexpr char ViewportProperty[] = "eapoPhoneScroll";

// Qt makes a press a double-click when it comes within the double-click
// interval of the previous press in the same window, wherever it lands: the
// distance is only checked on mouse moves between the two, and a finger that
// lifts and lands elsewhere makes none (QGuiApplicationPrivate::
// processMouseEvent). The widgets then never see that press (QWidgetWindow,
// QTBUG-25831) and get a double-click instead, which a scroller does not take
// for a press. So a second flick soon after the first did not scroll, and the
// double-click went to whatever lay under the finger: the filter picker chose
// the row, a knob went back to its default. A touch counts as a double tap
// only when the previous touch was a tap and this one lands on the same spot,
// as Android's GestureDetector decides; inside a scrolling viewport any other
// double-click from a touch goes on as the press it was.
class DoubleTapGuard final : public QObject
{
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		switch (event->type())
		{
		case QEvent::TouchBegin:
		case QEvent::TouchUpdate:
		case QEvent::TouchEnd:
		case QEvent::TouchCancel:
			// The window sees each touch once; widgets may see it again.
			if (qobject_cast<QWindow*>(watched) != nullptr)
				track(static_cast<const QTouchEvent*>(event));
			return false;
		case QEvent::MouseButtonDblClick:
		{
			auto* window = qobject_cast<QWindow*>(watched);
			const auto* mouse = static_cast<const QMouseEvent*>(event);
			if (window == nullptr || mouse->source() == Qt::MouseEventNotSynthesized || doubleTap()
				|| !insideScrollingViewport(mouse->globalPosition().toPoint()))
				return false;
			QMouseEvent press(QEvent::MouseButtonPress, mouse->position(), mouse->scenePosition(),
				mouse->globalPosition(), mouse->button(), mouse->buttons(), mouse->modifiers(),
				mouse->source(), mouse->pointingDevice());
			press.setTimestamp(mouse->timestamp());
			QCoreApplication::sendEvent(window, &press);
			return true;
		}
		default:
			return false;
		}
	}

private:
	struct Touch
	{
		QPointF start;
		qreal travel = 0;
		bool ended = false;
	};
	Touch previous;
	Touch current;

	void track(const QTouchEvent* touch)
	{
		if (touch->points().isEmpty())
			return;
		const QPointF at = touch->points().constFirst().globalPosition();
		if (touch->type() == QEvent::TouchBegin)
		{
			previous = current;
			current = Touch { at, 0, false };
			return;
		}
		current.travel = qMax(current.travel, (at - current.start).manhattanLength());
		if (touch->type() == QEvent::TouchEnd || touch->type() == QEvent::TouchCancel)
			current.ended = true;
	}

	bool doubleTap() const
	{
		// A tap moves less than a drag needs to start (PhoneScroll::DragStartMeters).
		const QScreen* screen = QGuiApplication::primaryScreen();
		const qreal tapTravel = screen != nullptr
			? screen->physicalDotsPerInch() * PhoneScroll::DragStartMeters / 0.0254 : 0;
		return previous.ended && previous.travel <= tapTravel
			&& (current.start - previous.start).manhattanLength() <= PhoneLayout::TouchTarget;
	}

	static bool insideScrollingViewport(const QPoint& globalPos)
	{
		for (const QWidget* widget = QApplication::widgetAt(globalPos); widget != nullptr; widget = widget->parentWidget())
		{
			if (widget->property(ViewportProperty).toBool())
				return true;
			if (widget->isWindow())
				break;
		}
		return false;
	}
};

// How a scroll starts in the shell's viewports. Qt answers first (an item
// view lays out its rows and keeps its selection across a scroll); the answer
// then changes in two cases.
//
// QAbstractScrollArea starts no scroll from a slider (canStartScrollingAt), so
// that the slider takes the drag at once: a scroll that started on a knob
// turned the knob and left the list where it was. The shell's viewports answer
// for sliders as Qt answers for any other spot. The slider still gets the press
// once the finger rests, and a knob then keeps the drag (PhoneScroll::claim).
//
// Qt judges the direction of a drag once, when the finger has travelled the
// drag start distance, and gives the scroll up for the rest of the touch when
// that first stretch went more sideways than up or down and the list cannot
// scroll sideways (QScrollerPrivate::moveWhilePressed). A thumb often starts a
// scroll so, and the list then stayed put however far the finger went, and the
// held-back press reached the control under it. Android starts a vertical list
// on vertical travel alone. A list that scrolls only up and down therefore
// reports a sideways range too small to move it (SidewaysRange), and the
// scroller never overshoots sideways. A slider lying sideways (a VST
// parameter) is left to Qt's rule: a sideways drag on it is meant for it.
class ScrollStart final : public QObject
{
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		if (event->type() != QEvent::ScrollPrepare || answering)
			return false;
		auto* viewport = qobject_cast<QWidget*>(watched);
		auto* area = viewport != nullptr ? qobject_cast<QAbstractScrollArea*>(viewport->parentWidget()) : nullptr;
		if (area == nullptr || area->viewport() != viewport)
			return false;
		auto* prepare = static_cast<QScrollPrepareEvent*>(event);
		answering = true;
		QCoreApplication::sendEvent(viewport, prepare);
		answering = false;

		const QWidget* child = viewport->childAt(prepare->startPos().toPoint());
		if (!prepare->isAccepted())
		{
			if (qobject_cast<const QAbstractSlider*>(child) == nullptr || qobject_cast<const QScrollBar*>(child) != nullptr)
				return true;
			const QScrollBar* horizontal = area->horizontalScrollBar();
			const QScrollBar* vertical = area->verticalScrollBar();
			prepare->setViewportSize(QSizeF(viewport->size()));
			prepare->setContentPosRange(QRectF(0, 0, horizontal->maximum(), vertical->maximum()));
			prepare->setContentPos(QPointF(horizontal->value(), vertical->value()));
			prepare->accept();
		}
		const auto* slider = qobject_cast<const QSlider*>(child);
		const bool sidewaysSlider = slider != nullptr && slider->orientation() == Qt::Horizontal;
		QRectF range = prepare->contentPosRange();
		if (range.width() <= 0 && range.height() > 0 && !sidewaysSlider)
		{
			range.setWidth(PhoneScroll::SidewaysRange);
			prepare->setContentPosRange(range);
		}
		return true;
	}

private:
	bool answering = false;
};
}

QScrollerProperties PhoneScroll::properties()
{
	QScrollerProperties properties;
	properties.setScrollMetric(QScrollerProperties::DragStartDistance, DragStartMeters);
	properties.setScrollMetric(QScrollerProperties::MaximumVelocity, MaximumVelocityMetersPerSecond);
	properties.setScrollMetric(QScrollerProperties::MousePressEventDelay, PressDelaySeconds);
	properties.setScrollMetric(QScrollerProperties::MaximumClickThroughVelocity, ClickThroughMetersPerSecond);
	properties.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy,
		QVariant::fromValue(QScrollerProperties::OvershootAlwaysOff));
	return properties;
}

void PhoneScroll::enable(QWidget* viewport)
{
	if (viewport == nullptr)
		return;
	QScroller::grabGesture(viewport, QScroller::LeftMouseButtonGesture);
	QScroller::scroller(viewport)->setScrollerProperties(properties());
	viewport->installEventFilter(new ScrollStart(viewport));
	viewport->setProperty(ViewportProperty, true);
	static QPointer<DoubleTapGuard> guard;
	if (guard == nullptr && QCoreApplication::instance() != nullptr)
	{
		guard = new DoubleTapGuard(QCoreApplication::instance());
		QCoreApplication::instance()->installEventFilter(guard);
	}
}

void PhoneScroll::claim(QWidget* control)
{
	if (control == nullptr || !PhoneLayout::active())
		return;
	// The nearest viewport with a scroller is the one that saw this press.
	// While the finger rests it is Pressed, waiting to see whether a drag
	// follows; stopping it there leaves it Inactive, and an inactive scroller
	// ignores the moves until the next press.
	for (QWidget* widget = control->parentWidget(); widget != nullptr; widget = widget->parentWidget())
	{
		if (QScroller::hasScroller(widget))
		{
			QScroller* scroller = QScroller::scroller(widget);
			if (scroller->state() == QScroller::Pressed)
				scroller->stop();
			return;
		}
		if (widget->isWindow())
			return;
	}
}
