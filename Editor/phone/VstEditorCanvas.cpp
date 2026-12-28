/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "VstEditorCanvas.h"

#include <algorithm>
#include <cmath>

#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QTouchEvent>
#include <QWheelEvent>

#include "Editor/SkinManager.h"

namespace
{
constexpr int LeftButton = 0;
constexpr int RightButton = 1;
constexpr int BackspaceKey = 0x08;
constexpr int DeleteKey = 0x2E;
constexpr int EnterKey = 0x0D;
constexpr int TabKey = 0x09;
// The most keystrokes one correction of the on-screen keyboard turns into.
constexpr int LongestErase = 64;

// The Windows virtual key of a key the plug-in gets as a key; 0 for the ones
// it gets as text or not at all.
int virtualKey(int key)
{
	switch (key)
	{
	case Qt::Key_Backspace: return BackspaceKey;
	case Qt::Key_Tab:
	case Qt::Key_Backtab: return TabKey;
	case Qt::Key_Return:
	case Qt::Key_Enter: return EnterKey;
	case Qt::Key_Escape: return 0x1B;
	case Qt::Key_End: return 0x23;
	case Qt::Key_Home: return 0x24;
	case Qt::Key_Left: return 0x25;
	case Qt::Key_Up: return 0x26;
	case Qt::Key_Right: return 0x27;
	case Qt::Key_Down: return 0x28;
	case Qt::Key_Delete: return DeleteKey;
	default: return 0;
	}
}

VstEditorGesture::Point point(const QPointF& at)
{
	return { at.x(), at.y() };
}

QPointF point(const VstEditorGesture::Point& at)
{
	return QPointF(at.x, at.y);
}

int button(const QMouseEvent* event)
{
	return event->button() == Qt::LeftButton ? LeftButton : event->button() == Qt::RightButton ? RightButton : -1;
}
}

VstEditorCanvas::VstEditorCanvas(VstEditorSource* source, QWidget* parent)
	: QWidget(parent), source(source)
{
	setObjectName(QStringLiteral("VstEditorCanvas"));
	setAttribute(Qt::WA_AcceptTouchEvents);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setFocusPolicy(Qt::StrongFocus);
	setMouseTracking(true);
	clock.start();
	pressTimer.setSingleShot(true);
	pressTimer.setTimerType(Qt::PreciseTimer);
	connect(&pressTimer, &QTimer::timeout, this, [this]() { run(gesture.elapsed(clock.elapsed())); });
	connect(source, &VstEditorSource::canvasChanged, this, &VstEditorCanvas::takePicture);
	// The system can put its keyboard away by itself (Back does on Android).
	connect(QGuiApplication::inputMethod(), &QInputMethod::visibleChanged, this, [this]() {
		const bool shown = QGuiApplication::inputMethod()->isVisible();
		if (!shown && keyboardSeen && keyboardOn)
			setKeyboard(false);
		keyboardSeen = shown;
	});
}

void VstEditorCanvas::setLive(bool live)
{
	if (isLive == live)
		return;
	isLive = live;
	pressTimer.stop();
	gesture.cancel();
	viewport.setHeld(false);
	if (!live)
		setKeyboard(false);
	placeChanged();
	update();
}

void VstEditorCanvas::fit()
{
	viewport.fit();
	placeChanged();
	update();
}

double VstEditorCanvas::devicePixels() const
{
	return viewport.scale() * devicePixelRatioF();
}

// The canvas's corner on a whole device pixel, so a picture that is not
// scaled is not blurred either.
QPointF VstEditorCanvas::corner() const
{
	const double ratio = devicePixelRatioF();
	const VstEditorViewport::Point offset = viewport.offset();
	return QPointF(std::round(offset.x * ratio) / ratio, std::round(offset.y * ratio) / ratio);
}

void VstEditorCanvas::placeChanged()
{
	if (viewport.fitted() == wasFitted)
		return;
	wasFitted = viewport.fitted();
	emit zoomChanged();
}

void VstEditorCanvas::takePicture(const QRect& dirty)
{
	if (source == nullptr || source->canvas().isNull())
		return;
	const QImage& picture = source->canvas();
	const QSize editor = source->editorSize();
	const VstEditorViewport::Point before = viewport.offset();
	const double scale = viewport.scale();
	viewport.setPicture(editor.width(), editor.height(), picture.width(), picture.height());
	const VstEditorViewport::Point after = viewport.offset();
	halve(dirty);
	placeChanged();
	if (dirty.contains(picture.rect()) || after.x != before.x || after.y != before.y || viewport.scale() != scale)
	{
		update();
		return;
	}
	const QRectF area(corner() + QPointF(dirty.topLeft()) * scale, QSizeF(dirty.size()) * scale);
	update(area.toAlignedRect().adjusted(-2, -2, 2, 2));
}

void VstEditorCanvas::halve(const QRect& dirty)
{
	const QImage& picture = source->canvas();
	if (devicePixels() >= 0.5)
	{
		half = QImage();
		return;
	}
	const QSize size((picture.width() + 1) / 2, (picture.height() + 1) / 2);
	QRect area = dirty.intersected(picture.rect());
	if (half.size() != size)
	{
		half = QImage(size, QImage::Format_RGB32);
		area = picture.rect();
	}
	const int right = picture.width() - 1;
	const int bottom = picture.height() - 1;
	for (int y = area.top() / 2; y <= area.bottom() / 2; ++y)
	{
		const auto* upper = reinterpret_cast<const QRgb*>(picture.constScanLine(2 * y));
		const auto* lower = reinterpret_cast<const QRgb*>(picture.constScanLine(std::min(2 * y + 1, bottom)));
		auto* target = reinterpret_cast<QRgb*>(half.scanLine(y));
		for (int x = area.left() / 2; x <= area.right() / 2; ++x)
		{
			const int left = 2 * x;
			const int next = std::min(left + 1, right);
			const auto mean = [&](int (*channel)(QRgb)) {
				return (channel(upper[left]) + channel(upper[next]) + channel(lower[left]) + channel(lower[next]) + 2) / 4;
			};
			target[x] = qRgb(mean(qRed), mean(qGreen), mean(qBlue));
		}
	}
}

void VstEditorCanvas::paintEvent(QPaintEvent* event)
{
	QPainter painter(this);
	painter.fillRect(event->rect(), QColor(SkinManager::instance()->tokens().background));
	if (!live() || source->canvas().isNull())
		return;
	if (devicePixels() < 0.5 && half.isNull())
		halve(source->canvas().rect());
	const bool halved = devicePixels() < 0.5;
	const QImage& picture = halved ? half : source->canvas();
	const double scale = viewport.scale() * (halved ? 2.0 : 1.0);
	const QPointF origin = corner();
	const QRectF exposed((QPointF(event->rect().topLeft()) - origin) / scale, QSizeF(event->rect().size()) / scale);
	// Two pixels more on each side, for smooth scaling to read.
	const QRect part = exposed.toAlignedRect().adjusted(-2, -2, 2, 2).intersected(picture.rect());
	if (part.isEmpty())
		return;
	// Whole multiples show the plug-in's own pixels; anything else is smoothed.
	const double pixels = scale * devicePixelRatioF();
	painter.setRenderHint(QPainter::SmoothPixmapTransform,
		pixels < 1.0 || std::abs(pixels - std::round(pixels)) > 0.001);
	painter.drawImage(QRectF(origin + QPointF(part.topLeft()) * scale, QSizeF(part.size()) * scale), picture, QRectF(part));
}

void VstEditorCanvas::resizeEvent(QResizeEvent* event)
{
	QWidget::resizeEvent(event);
	viewport.setView(width(), height(), devicePixelRatioF());
	placeChanged();
	update();
}

bool VstEditorCanvas::event(QEvent* event)
{
	switch (event->type())
	{
	case QEvent::TouchBegin:
	case QEvent::TouchUpdate:
	case QEvent::TouchEnd:
	case QEvent::TouchCancel:
		// Accepted even before the picture is there, or Qt would make mouse
		// events of the touch.
		touched(static_cast<const QTouchEvent*>(event));
		event->accept();
		return true;
	case QEvent::DevicePixelRatioChange:
		viewport.setView(width(), height(), devicePixelRatioF());
		update();
		break;
	default:
		break;
	}
	return QWidget::event(event);
}

void VstEditorCanvas::touched(const QTouchEvent* touch)
{
	if (!live())
		return;
	if (touch->type() == QEvent::TouchCancel)
		run(gesture.cancel());
	else
	{
		std::vector<VstEditorGesture::Finger> fingers;
		for (const QEventPoint& finger : touch->points())
			fingers.push_back({ finger.id(), point(finger.position()), finger.state() == QEventPoint::Released });
		run(gesture.touch(clock.elapsed(), fingers));
	}
}

void VstEditorCanvas::run(const std::vector<VstEditorGesture::Action>& actions)
{
	if (!live())
		return;
	// A menu that opens under a finger must not move the picture until the
	// finger is up: the plug-in would take it for a drag to another entry.
	if (gesture.active())
		viewport.setHeld(true);
	for (const VstEditorGesture::Action& action : actions)
	{
		const QPointF at = point(action.at);
		switch (action.kind)
		{
		case VstEditorGesture::Action::Kind::Press:
			sendPointer(VstEditorSource::Input::PointerMove, at, 0);
			sendPointer(VstEditorSource::Input::PointerDown, at, LeftButton);
			break;
		case VstEditorGesture::Action::Kind::Move:
			sendPointer(VstEditorSource::Input::PointerMove, at, 0);
			break;
		case VstEditorGesture::Action::Kind::Release:
			sendPointer(VstEditorSource::Input::PointerUp, at, LeftButton);
			break;
		case VstEditorGesture::Action::Kind::RightClick:
			sendPointer(VstEditorSource::Input::PointerMove, at, 0);
			sendPointer(VstEditorSource::Input::PointerDown, at, RightButton);
			sendPointer(VstEditorSource::Input::PointerUp, at, RightButton);
			break;
		case VstEditorGesture::Action::Kind::Zoom:
			viewport.pinch({ action.from.x, action.from.y }, { action.at.x, action.at.y }, action.factor);
			placeChanged();
			update();
			break;
		}
	}
	if (!gesture.active())
	{
		viewport.setHeld(false);
		placeChanged();
		update();
	}
	if (const std::optional<int64_t> deadline = gesture.deadline())
		pressTimer.start(int(std::max<int64_t>(0, *deadline - clock.elapsed())));
	else
		pressTimer.stop();
}

QPoint VstEditorCanvas::canvasPoint(const QPointF& at) const
{
	const VstEditorViewport::Point canvas = viewport.toCanvas({ at.x(), at.y() });
	return QPoint(int(std::floor(canvas.x)), int(std::floor(canvas.y)));
}

void VstEditorCanvas::sendPointer(VstEditorSource::Input input, const QPointF& at, int value)
{
	if (!live())
		return;
	const QPoint canvas = canvasPoint(at);
	if (input == VstEditorSource::Input::PointerDown)
	{
		pressedAt = at;
		viewport.setPressed({ double(canvas.x()), double(canvas.y()) });
		if (keyboardOn)
			QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
	}
	source->send(input, canvas, value);
}

void VstEditorCanvas::mousePressEvent(QMouseEvent* event)
{
	event->accept();
	if (button(event) < 0)
		return;
	viewport.setHeld(true);
	sendPointer(VstEditorSource::Input::PointerMove, event->position(), 0);
	sendPointer(VstEditorSource::Input::PointerDown, event->position(), button(event));
}

void VstEditorCanvas::mouseDoubleClickEvent(QMouseEvent* event)
{
	// The plug-in tells a double click itself, from two presses.
	mousePressEvent(event);
}

void VstEditorCanvas::mouseMoveEvent(QMouseEvent* event)
{
	event->accept();
	sendPointer(VstEditorSource::Input::PointerMove, event->position(), 0);
}

void VstEditorCanvas::mouseReleaseEvent(QMouseEvent* event)
{
	event->accept();
	if (button(event) < 0)
		return;
	sendPointer(VstEditorSource::Input::PointerUp, event->position(), button(event));
	if (event->buttons() == Qt::NoButton)
	{
		viewport.setHeld(false);
		placeChanged();
		update();
	}
}

void VstEditorCanvas::wheelEvent(QWheelEvent* event)
{
	event->accept();
	if (event->angleDelta().y() != 0)
		sendPointer(VstEditorSource::Input::Wheel, event->position(), event->angleDelta().y());
}

void VstEditorCanvas::setKeyboard(bool on)
{
	if (keyboardOn == on)
		return;
	keyboardOn = on;
	QInputMethod* method = QGuiApplication::inputMethod();
	if (on)
	{
		setAttribute(Qt::WA_InputMethodEnabled);
		// Letters go to the plug-in as they are typed: nothing is guessed,
		// capitalised or held back as a suggestion.
		setInputMethodHints(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
		setFocus(Qt::OtherFocusReason);
		method->update(Qt::ImQueryAll);
		method->show();
	}
	else
	{
		method->hide();
		setAttribute(Qt::WA_InputMethodEnabled, false);
		method->update(Qt::ImEnabled);
	}
	emit keyboardChanged();
}

void VstEditorCanvas::sendKey(VstEditorSource::Input input, int key)
{
	if (live())
		source->send(input, canvasPoint(pressedAt), key);
}

void VstEditorCanvas::sendStroke(int key)
{
	sendKey(VstEditorSource::Input::KeyDown, key);
	sendKey(VstEditorSource::Input::KeyUp, key);
}

void VstEditorCanvas::sendText(const QString& text)
{
	for (const QChar unit : text)
	{
		if (unit == QLatin1Char('\n') || unit == QLatin1Char('\r'))
			sendStroke(EnterKey);
		else if (unit == QLatin1Char('\t'))
			sendStroke(TabKey);
		else if (unit.unicode() >= 0x20 && unit.unicode() != 0x7F && live())
			source->send(VstEditorSource::Input::Text, canvasPoint(pressedAt), unit.unicode());
	}
}

void VstEditorCanvas::keyPressEvent(QKeyEvent* event)
{
	// Back belongs to the view, and so does every key while the keyboard is
	// away.
	if (!keyboardOn || event->key() == Qt::Key_Back)
	{
		event->ignore();
		return;
	}
	event->accept();
	if (const int key = virtualKey(event->key()))
		sendKey(VstEditorSource::Input::KeyDown, key);
	else
		sendText(event->text());
}

void VstEditorCanvas::keyReleaseEvent(QKeyEvent* event)
{
	if (!keyboardOn || event->key() == Qt::Key_Back)
	{
		event->ignore();
		return;
	}
	event->accept();
	const int key = virtualKey(event->key());
	if (key != 0 && !event->isAutoRepeat())
		sendKey(VstEditorSource::Input::KeyUp, key);
}

void VstEditorCanvas::inputMethodEvent(QInputMethodEvent* event)
{
	event->accept();
	if (!keyboardOn)
		return;
	// The keyboard erases by replacing text around the cursor with nothing.
	const int erased = std::clamp(event->replacementLength(), 0, LongestErase);
	const int before = std::clamp(-event->replacementStart(), 0, erased);
	for (int count = 0; count < before; ++count)
		sendStroke(BackspaceKey);
	for (int count = before; count < erased; ++count)
		sendStroke(DeleteKey);
	sendText(event->commitString());
}

QVariant VstEditorCanvas::inputMethodQuery(Qt::InputMethodQuery query) const
{
	switch (query)
	{
	case Qt::ImEnabled:
		return keyboardOn;
	case Qt::ImCursorRectangle:
	case Qt::ImAnchorRectangle:
		// The text field the user tapped is there.
		return QRectF(pressedAt - QPointF(1, 12), QSizeF(2, 24));
	case Qt::ImSurroundingText:
	case Qt::ImCurrentSelection:
	case Qt::ImTextBeforeCursor:
	case Qt::ImTextAfterCursor:
		return QString();
	case Qt::ImCursorPosition:
	case Qt::ImAnchorPosition:
	case Qt::ImAbsolutePosition:
		return 0;
	default:
		return QWidget::inputMethodQuery(query);
	}
}

bool VstEditorCanvas::focusNextPrevChild(bool next)
{
	// Tab goes to the plug-in while the keyboard is on.
	return !keyboardOn && QWidget::focusNextPrevChild(next);
}
