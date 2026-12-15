/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "DialogChrome.h"

#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QLayout>
#include <QOperatingSystemVersion>
#include <QPainter>
#include <QRegion>

#define WIN32_LEAN_AND_MEAN
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

#include "TitleBar.h"
#include "TitleBarSkin.h"
#include "Editor/phone/PhoneLayout.h"
#ifdef Q_OS_WIN
#include "Editor/helpers/WindowFrameHitTest.h"
#endif

void DialogChrome::attach(QDialog* dialog)
{
	if (dialog == nullptr || dialog->layout() == nullptr)
		return;
	// A phone window has no caption and no window buttons, and neither do its
	// dialogs (docs/PhoneLayout.md).
	if (PhoneLayout::active())
		return;
	if (dialog->findChild<DialogChrome*>(QString(), Qt::FindDirectChildrenOnly) != nullptr)
		return;
	new DialogChrome(dialog);
}

DialogChrome::DialogChrome(QDialog* dialog)
	: QObject(dialog), dialog(dialog)
{
	titleBar = new TitleBar(dialog, dialog, /*dialogMode=*/ true);
	// QLayout::setMenuBar parks the strip above the layout's content area,
	// full width, without disturbing the dialog's own grid.
	dialog->layout()->setMenuBar(titleBar);

	// Force the native window into existence, then cache its handle so
	// nativeEventFilter never has to call winId() again (see the header).
	hostWinId = dialog->winId();
	setNativeFilter(true);

	// Watch the dialog itself so the native filter comes back out on hide,
	// before Qt destroys the native window.
	dialog->installEventFilter(this);

	applyFrame();
	updateOutline();
}

void DialogChrome::applyFrame()
{
#ifdef Q_OS_WIN
	const HWND hwnd = reinterpret_cast<HWND>(hostWinId);
	// A frame that reaches one pixel into the client area: DWM draws a
	// window's shadow only around a frame, and WM_NCCALCSIZE leaves none.
	const MARGINS shadowFrame = {1, 1, 1, 1};
	DwmExtendFrameIntoClientArea(hwnd, &shadowFrame);
	// Recalculate the non-client area now that WM_NCCALCSIZE is handled.
	SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
		SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
}

bool DialogChrome::outlines() const
{
	// Windows 11 draws its own border around a window with a frame, and a
	// test may ask for the line on any system to look at it.
	if (qEnvironmentVariableIsSet("EAPO_FORCE_WINDOW_OUTLINE"))
		return dialog != nullptr && !dialog->isMaximized() && !dialog->isFullScreen();
#ifdef Q_OS_WIN
	return dialog != nullptr && QOperatingSystemVersion::current() < QOperatingSystemVersion::Windows11
		&& !dialog->isMaximized() && !dialog->isFullScreen();
#else
	return false;
#endif
}

void DialogChrome::updateOutline()
{
	// The layout, and the caption strip it carries as its menu bar, sit
	// inside the dialog's contents rectangle; the margin is the line.
	const int edge = outlines() ? 1 : 0;
	const QMargins margins(edge, edge, edge, edge);
	if (dialog->contentsMargins() != margins)
		dialog->setContentsMargins(margins);
	dialog->update();
}

void DialogChrome::paintOutline()
{
	const TitleBarSkin* skin = TitleBarSkin::current();
	const QColor edge = skin != nullptr ? skin->windowEdge(dialog->isActiveWindow()) : dialog->palette().color(QPalette::Mid);
	QPainter painter(dialog);
	for (const QRect& part : QRegion(dialog->rect()).subtracted(QRegion(dialog->contentsRect())))
		painter.fillRect(part, edge);
}

DialogChrome::~DialogChrome()
{
	setNativeFilter(false);
}

void DialogChrome::setNativeFilter(bool installed)
{
	if (installed == nativeFilterInstalled)
		return;
	if (installed)
		QCoreApplication::instance()->installNativeEventFilter(this);
	else
		QCoreApplication::instance()->removeNativeEventFilter(this);
	nativeFilterInstalled = installed;
}

bool DialogChrome::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == dialog)
	{
		// Hide fires on every close path (accept, reject, Esc, the custom X)
		// before Qt destroys the native window, so dropping the native filter
		// here keeps every teardown message away from nativeEventFilter. A
		// later show (a reused dialog) reinstates it.
		if (event->type() == QEvent::Hide)
			setNativeFilter(false);
		else if (event->type() == QEvent::Show)
		{
			hostWinId = dialog->winId();
			setNativeFilter(true);
			// A dialog shown again may have a new native window.
			applyFrame();
			updateOutline();
		}
		else if (event->type() == QEvent::WindowStateChange || event->type() == QEvent::ActivationChange)
		{
			updateOutline();
		}
		else if (event->type() == QEvent::Paint && !paintingDialog && outlines())
		{
			// The dialog paints itself first, then the line goes over its
			// margin: a filter runs before the dialog's own handler, so the
			// event is delivered here and marked handled.
			paintingDialog = true;
			static_cast<QObject*>(dialog)->event(event);
			paintOutline();
			paintingDialog = false;
			return true;
		}
	}
	return QObject::eventFilter(watched, event);
}

bool DialogChrome::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
	if (eventType != QByteArrayLiteral("windows_generic_MSG"))
		return false;

	MSG* msg = static_cast<MSG*>(message);
	const HWND host = reinterpret_cast<HWND>(hostWinId);
	if (dialog == nullptr)
		return false;
	if (msg->hwnd != host)
		return WindowFrameHitTest::forwardFromChild(dialog, titleBar, host, msg, result);

	return WindowFrameHitTest::handle(dialog, titleBar, msg, result);
#else
	Q_UNUSED(eventType);
	Q_UNUSED(message);
	Q_UNUSED(result);
	return false;
#endif
}
