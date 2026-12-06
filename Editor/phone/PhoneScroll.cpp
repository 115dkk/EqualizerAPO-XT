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
// the row, a knob went back to its default. Inside a scrolling viewport every
// double-click from a touch goes on as the press it was, so the scroller can
// take the touch. A touch is a double tap only when the previous touch was a
// tap, this one lands on the same spot, as Android's GestureDetector decides,
// and it lifts as a tap too: a scroll that starts right after a tap beside it
// is a scroll. The widget then gets the double-click and its release alone, as
// from a mouse: the press and release the scroller hands over for that tap are
// dropped, or a routing cell, which toggles on a press and opens its editor on
// a double-click, would toggle back.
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
			if (window == nullptr || replaying || mouse->source() == Qt::MouseEventNotSynthesized
				|| !insideScrollingViewport(mouse->globalPosition().toPoint()))
				return false;
			pendingDoubleTap = doubleTap();
			QMouseEvent press(QEvent::MouseButtonPress, mouse->position(), mouse->scenePosition(),
				mouse->globalPosition(), mouse->button(), mouse->buttons(), mouse->modifiers(),
				mouse->source(), mouse->pointingDevice());
			press.setTimestamp(mouse->timestamp());
			QCoreApplication::sendEvent(window, &press);
			return true;
		}
		case QEvent::MouseButtonPress:
			return droppingClick && qobject_cast<QWidget*>(watched) != nullptr
				&& static_cast<const QMouseEvent*>(event)->source() != Qt::MouseEventNotSynthesized;
		case QEvent::MouseButtonRelease:
		{
			const auto* mouse = static_cast<const QMouseEvent*>(event);
			if (droppingClick && qobject_cast<QWidget*>(watched) != nullptr
				&& mouse->source() != Qt::MouseEventNotSynthesized)
				return true;
			auto* window = qobject_cast<QWindow*>(watched);
			if (window == nullptr || !pendingDoubleTap || replaying)
				return false;
			pendingDoubleTap = false;
			if (mouse->source() == Qt::MouseEventNotSynthesized || current.travel > tapTravel())
				return false;
			// While this release goes through, the scroller hands the widget the
			// press it held back and a release: a click, which is dropped. A
			// press that already went out after the press delay stays, and so
			// does the release that follows it.
			droppingClick = mouse->timestamp() < current.startTime + quint64(PhoneScroll::PressDelaySeconds * 1000);
			// Once this release has gone through: the double-click and its
			// release, as a mouse makes them.
			const QPointer<QWindow> target(window);
			const QPointF position = mouse->position();
			const QPointF scene = mouse->scenePosition();
			const QPointF global = mouse->globalPosition();
			const Qt::MouseButton button = mouse->button();
			const Qt::KeyboardModifiers modifiers = mouse->modifiers();
			const Qt::MouseEventSource source = mouse->source();
			const QPointingDevice* device = mouse->pointingDevice();
			const quint64 timestamp = mouse->timestamp();
			QMetaObject::invokeMethod(this, [=, this]() {
				droppingClick = false;
				if (target == nullptr)
					return;
				replaying = true;
				QMouseEvent doubleClick(QEvent::MouseButtonDblClick, position, scene, global, button, button,
					modifiers, source, device);
				doubleClick.setTimestamp(timestamp);
				QCoreApplication::sendEvent(target, &doubleClick);
				QMouseEvent release(QEvent::MouseButtonRelease, position, scene, global, button, Qt::NoButton,
					modifiers, source, device);
				release.setTimestamp(timestamp);
				QCoreApplication::sendEvent(target, &release);
				replaying = false;
			}, Qt::QueuedConnection);
			return false;
		}
		default:
			return false;
		}
	}

private:
	struct Touch
	{
		QPointF start;
		quint64 startTime = 0;
		qreal travel = 0;
		bool ended = false;
	};
	Touch previous;
	Touch current;
	// The touch on now began as a double tap; it stays one if it lifts as a tap.
	bool pendingDoubleTap = false;
	// Set while the double-click of a double tap goes out.
	bool replaying = false;
	// Set while the click the scroller hands over for a double tap's second
	// tap goes through, which is dropped.
	bool droppingClick = false;

	void track(const QTouchEvent* touch)
	{
		if (touch->points().isEmpty())
			return;
		const QPointF at = touch->points().constFirst().globalPosition();
		if (touch->type() == QEvent::TouchBegin)
		{
			previous = current;
			current = Touch { at, touch->timestamp(), 0, false };
			return;
		}
		current.travel = qMax(current.travel, (at - current.start).manhattanLength());
		if (touch->type() == QEvent::TouchEnd || touch->type() == QEvent::TouchCancel)
			current.ended = true;
	}

	// A tap moves less than a drag needs to start (PhoneScroll::DragStartMeters).
	static qreal tapTravel()
	{
		const QScreen* screen = QGuiApplication::primaryScreen();
		return screen != nullptr ? screen->physicalDotsPerInch() * PhoneScroll::DragStartMeters / 0.0254 : 0;
	}

	bool doubleTap() const
	{
		return previous.ended && previous.travel <= tapTravel()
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
// parameter) and a viewport that scrolls sideways inside the list (the Send
// card's routing board) are left to Qt's rule: a sideways drag there is meant
// for them.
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
		bool sidewaysTaken = slider != nullptr && slider->orientation() == Qt::Horizontal;
		// Inside another finger-scrolled viewport (the Send card's routing
		// board in the card list) that one takes a sideways drag.
		for (const QWidget* widget = child; widget != nullptr && widget != viewport && !sidewaysTaken;
			widget = widget->parentWidget())
			sidewaysTaken = widget->property(ViewportProperty).toBool();
		QRectF range = prepare->contentPosRange();
		if (range.width() <= 0 && range.height() > 0 && !sidewaysTaken)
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
