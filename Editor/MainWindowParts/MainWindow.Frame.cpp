/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer forked from Equalizer APO.
	Copyright (C) 2014 Jonas Thedering (Equalizer APO)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Custom window chrome: the native Windows caption is removed (the window
	keeps its WS_CAPTION/WS_THICKFRAME styles so DWM snap, animations and
	native resize stay intact) and a skinnable TitleBar widget plus the menu
	bar take its place via QMainWindow::setMenuWidget. WM_NCCALCSIZE consumes
	the caption area; WM_NCHITTEST hands back HTCAPTION over the title strip
	and the resize-border codes along the edges, so moving, snapping and
	resizing remain native. interface/nativeTitleBar (registry) is the escape
	hatch: machines where custom chrome misbehaves can restore the stock
	caption with one toggle + restart.

	With the caption gone, Windows 10 also stops drawing the window's shadow
	and its one-pixel border. The frame is extended one pixel into the client
	area so DWM draws the shadow again, and the window paints the border
	itself (outlinesWindow). Windows 11 draws a border around such a window on
	its own.
*/

#include "Editor/helpers/EditorSettingsStore.h"
#include <QLayout>
#include "services/registry/RegistryPaths.h"
#include <QEvent>
#include <QMenuBar>
#include <QOperatingSystemVersion>
#include <QPainter>
#include <QPaintEvent>
#include <QRegion>
#include <QSettings>
#include <QVBoxLayout>

#define WIN32_LEAN_AND_MEAN
#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

#include "Editor/phone/PhoneLayout.h"
#include "Editor/widgets/TitleBar.h"
#include "services/settings/EditorSettings.h"
#ifdef Q_OS_WIN
#include "Editor/helpers/WindowFrameHitTest.h"
#endif
#include "MainWindow.h"
#include "SkinManager.h"
#include "ui_MainWindow.h"

void MainWindow::setupWindowChrome()
{
	if (PhoneLayout::active())
	{
		setupPhoneShell();
		return;
	}
	QSettings settings = EditorSettingsStore::openStore();
	// The legacy editor keeps the stock Windows caption: the custom title strip
	// is part of the modern presentation.
	useCustomFrame = !settings.value(QLatin1String(EditorSettings::Keys::NativeTitleBar), false).toBool()
		&& EditorSettings::readListMode(settings) != EditorSettings::ListMode::LegacyEditor;
	if (!useCustomFrame)
		return;

	// The title strip and the menu bar share the QMainWindow menu-widget slot.
	titleBar = new TitleBar(this);
	QWidget* chromeHost = new QWidget(this);
	chromeHost->setObjectName(QStringLiteral("WindowChromeHost"));
	chromeHost->setAttribute(Qt::WA_StyledBackground, true);
	QVBoxLayout* chromeLayout = new QVBoxLayout(chromeHost);
	chromeLayout->setContentsMargins(0, 0, 0, 0);
	chromeLayout->setSpacing(0);
	chromeLayout->addWidget(titleBar);
	QMenuBar* menu = ui->menuBar;
	menu->setParent(chromeHost);
	chromeLayout->addWidget(menu);
	setMenuWidget(chromeHost);

#ifdef Q_OS_WIN
	HWND hwnd = reinterpret_cast<HWND>(winId());
	// A frame that reaches one pixel into the client area: DWM draws a
	// window's shadow only around a frame, and WM_NCCALCSIZE leaves none.
	const MARGINS shadowFrame = {1, 1, 1, 1};
	DwmExtendFrameIntoClientArea(hwnd, &shadowFrame);
	// Recalculate the non-client area now that WM_NCCALCSIZE is handled.
	SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
		SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

	// nativeEvent below only sees this window's own HWND; native children
	// that cover the caption or the edges hand those points back to it.
	frameChildForwarder = std::make_unique<WindowFrameHitTest::ChildHitForwarder>(this, titleBar, hwnd);
#endif
	updateWindowOutline();
}

bool MainWindow::outlinesWindow() const
{
#ifdef Q_OS_WIN
	return useCustomFrame && titleBar != nullptr
		&& QOperatingSystemVersion::current() < QOperatingSystemVersion::Windows11
		&& !isMaximized() && !isFullScreen();
#else
	// Elsewhere the window manager keeps its own frame around the title strip.
	return false;
#endif
}

void MainWindow::updateWindowOutline()
{
	// QMainWindow lays its menu widget, toolbars, docks and central widget
	// out inside contentsRect, so the margin is the only part left to paint.
	const int edge = outlinesWindow() ? 1 : 0;
	const QMargins margins(edge, edge, edge, edge);
	if (contentsMargins() != margins)
		setContentsMargins(margins);
	update(QRegion(rect()).subtracted(QRegion(contentsRect())));
}

void MainWindow::changeEvent(QEvent* event)
{
	QMainWindow::changeEvent(event);
	// Maximized, the window has no edge to draw; inactive, the outline steps
	// back to a lighter line as the native border does.
	if (event->type() == QEvent::WindowStateChange || event->type() == QEvent::ActivationChange)
		updateWindowOutline();
}

void MainWindow::paintEvent(QPaintEvent* event)
{
	QMainWindow::paintEvent(event);
	if (!outlinesWindow())
		return;
	const SkinTokens& tokens = SkinManager::instance()->tokens();
	const QColor color(isActiveWindow() ? tokens.controlEdge : tokens.borderStrong);
	QPainter painter(this);
	for (const QRect& part : QRegion(rect()).subtracted(QRegion(contentsRect())))
		painter.fillRect(part, color);
}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
	if (!useCustomFrame || eventType != QByteArrayLiteral("windows_generic_MSG"))
		return QMainWindow::nativeEvent(eventType, message, result);

	MSG* msg = static_cast<MSG*>(message);
	if (WindowFrameHitTest::handle(this, titleBar, msg, result))
		return true;

#endif
	return QMainWindow::nativeEvent(eventType, message, result);
}
