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
#include <QScrollArea>
#include <QScrollBar>
#include <QScrollEvent>
#include <QScroller>
#include <QScrollerProperties>
#include <QSet>
#include <QSlider>
#include <QStyle>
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
// tap and this one lands on the same spot, as Android's GestureDetector
// decides. The press the scroller then hands to the widget, when the finger
// lifts or after the press delay, goes to it as the double-click instead,
// followed by the release, as from a mouse. A routing cell, which toggles on a
// press and opens its editor on a double-click, so toggles once. A touch that
// turns into a scroll before the scroller hands anything over is a scroll.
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
			if (window == nullptr || mouse->source() == Qt::MouseEventNotSynthesized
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
		{
			// The first press a widget gets during a double tap is the double-click.
			auto* widget = qobject_cast<QWidget*>(watched);
			const auto* mouse = static_cast<const QMouseEvent*>(event);
			if (!pendingDoubleTap || widget == nullptr || mouse->source() == Qt::MouseEventNotSynthesized)
				return false;
			pendingDoubleTap = false;
			QMouseEvent doubleClick(QEvent::MouseButtonDblClick, mouse->position(), mouse->scenePosition(),
				mouse->globalPosition(), mouse->button(), mouse->buttons(), mouse->modifiers(),
				mouse->source(), mouse->pointingDevice());
			doubleClick.setTimestamp(mouse->timestamp());
			QCoreApplication::sendEvent(widget, &doubleClick);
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
	// The touch on now is a double tap whose double-click has not reached a
	// widget yet.
	bool pendingDoubleTap = false;

	void track(const QTouchEvent* touch)
	{
		if (touch->points().isEmpty())
			return;
		const QPointF at = touch->points().constFirst().globalPosition();
		if (touch->type() == QEvent::TouchBegin)
		{
			previous = current;
			current = Touch { at, 0, false };
			pendingDoubleTap = false;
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

// A tap shorter than the press delay reaches the control under it only when
// the finger lifts: the scroller then sends the control the press it held
// back and the release, from inside its own handling of the lift
// (PressDelayHandler::released in qflickgesture.cpp). While it sends, every
// scroller in the application ignores input (shouldEventBeIgnored). A control
// that runs an event loop on that release, as the row that adds a filter does
// for the picker sheet (FilterTable::chooseFilterTemplate), so kept every
// scroller deaf for as long as the loop ran: the picker's list did not follow
// the finger, only its scroll bar moved. Such a release therefore reaches the
// control from the event loop, once the scroller has finished sending. The
// release a control gets after a press the scroller sent on its timer comes
// from the finger itself and goes on at once.
class HandedTapRelease final : public QObject
{
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		switch (event->type())
		{
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonDblClick:
		{
			// Inside a scrolling viewport the scroller takes the finger's own
			// press, so a press that reaches a control there is one it sent.
			auto* widget = qobject_cast<QWidget*>(watched);
			if (widget == nullptr || !insideScrollingViewport(widget))
				return false;
			pressed = widget;
			QMetaObject::invokeMethod(this, [this]() { pressed = nullptr; }, Qt::QueuedConnection);
			return false;
		}
		case QEvent::MouseButtonRelease:
		{
			if (deferred.remove(event))
				return false;
			auto* widget = qobject_cast<QWidget*>(watched);
			if (widget == nullptr || widget != pressed)
				return false;
			pressed = nullptr;
			const auto* mouse = static_cast<const QMouseEvent*>(event);
			auto* release = new QMouseEvent(QEvent::MouseButtonRelease, mouse->position(), mouse->scenePosition(),
				mouse->globalPosition(), mouse->button(), mouse->buttons(), mouse->modifiers(), mouse->source(),
				mouse->pointingDevice());
			release->setTimestamp(mouse->timestamp());
			deferred.insert(release);
			QCoreApplication::postEvent(widget, release);
			return true;
		}
		default:
			return false;
		}
	}

private:
	// The control the scroller has just sent a press, until the event loop
	// next runs: the release it sends in the same breath is the tap's.
	QPointer<QWidget> pressed;
	// Releases posted here, let through when they arrive.
	QSet<const QEvent*> deferred;

	static bool insideScrollingViewport(const QWidget* widget)
	{
		for (; widget != nullptr && !widget->isWindow(); widget = widget->parentWidget())
		{
			if (widget->property(ViewportProperty).toBool())
				return true;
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

// How a scroll area shows a list pulled past its end. Qt moves the viewport
// itself by the overshoot (QAbstractScrollArea::event, QEvent::Scroll). A
// widget that moves keeps the pixels already drawn only when it is opaque and
// nothing overlaps it (QWidgetPrivate::moveRect); the viewport is neither, so
// every frame of a pull past the end, and of the bounce back, drew the whole
// list again. On a phone a pull past the top took 28 ms a frame against 20 ms
// in the middle of the list. The scroll area's own widget moves by the
// overshoot instead, as it moves for any scroll, and the viewport stays put.
// An item view, which has no such widget, is left to Qt.
class ContentOvershoot final : public QObject
{
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		if (event->type() != QEvent::Scroll)
			return false;
		auto* viewport = qobject_cast<QWidget*>(watched);
		auto* area = viewport != nullptr ? qobject_cast<QScrollArea*>(viewport->parentWidget()) : nullptr;
		QWidget* content = area != nullptr ? area->widget() : nullptr;
		if (area == nullptr || area->viewport() != viewport || content == nullptr)
			return false;
		const auto* scroll = static_cast<const QScrollEvent*>(event);
		QScrollBar* horizontal = area->horizontalScrollBar();
		QScrollBar* vertical = area->verticalScrollBar();
		horizontal->setValue(static_cast<int>(scroll->contentPos().x()));
		vertical->setValue(static_cast<int>(scroll->contentPos().y()));
		// Where the scroll area puts its widget for these scroll bar values
		// (QScrollAreaPrivate::updateWidgetPosition), worked out here rather
		// than read back, because the widget is still off by the last
		// overshoot when the values have not changed.
		const Qt::LayoutDirection direction = area->layoutDirection();
		const QRect scrolled = QStyle::visualRect(direction, viewport->rect(),
			QRect(QPoint(-horizontal->value(), -vertical->value()), content->size()));
		const QRect aligned = QStyle::alignedRect(direction, area->alignment(), content->size(), viewport->rect());
		const QPoint resting(content->width() < viewport->width() ? aligned.x() : scrolled.x(),
			content->height() < viewport->height() ? aligned.y() : scrolled.y());
		const QPoint target = resting - scroll->overshootDistance().toPoint();
		if (content->pos() != target)
			content->move(target);
		return true;
	}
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
	QScrollerProperties scrollerProperties = properties();
	const auto* area = qobject_cast<const QScrollArea*>(viewport->parentWidget());
	if (area != nullptr && area->viewport() == viewport)
	{
		// The scroller reads the finger in the viewport's coordinates. While
		// Qt moved the viewport along with a pull past the end, the finger
		// seemed to travel less by what the viewport had moved, so a
		// resistance r gave a pull of r / (1 + r) of the finger's travel,
		// a third for Qt's 0.5. ContentOvershoot keeps the viewport still,
		// and the same pull needs that third set directly.
		const qreal resistance
			= scrollerProperties.scrollMetric(QScrollerProperties::OvershootDragResistanceFactor).toReal();
		scrollerProperties.setScrollMetric(QScrollerProperties::OvershootDragResistanceFactor,
			resistance / (1 + resistance));
	}
	QScroller::scroller(viewport)->setScrollerProperties(scrollerProperties);
	viewport->installEventFilter(new ScrollStart(viewport));
	viewport->installEventFilter(new ContentOvershoot(viewport));
	viewport->setProperty(ViewportProperty, true);
	static QPointer<DoubleTapGuard> guard;
	static QPointer<HandedTapRelease> handedRelease;
	if (guard == nullptr && QCoreApplication::instance() != nullptr)
	{
		guard = new DoubleTapGuard(QCoreApplication::instance());
		QCoreApplication::instance()->installEventFilter(guard);
	}
	if (handedRelease == nullptr && QCoreApplication::instance() != nullptr)
	{
		handedRelease = new HandedTapRelease(QCoreApplication::instance());
		QCoreApplication::instance()->installEventFilter(handedRelease);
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
