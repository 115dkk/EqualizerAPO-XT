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
*/

#include "Editor/helpers/EditorSettingsStore.h"
#include <QLayout>
#include "services/registry/RegistryPaths.h"
#include <QMenuBar>
#include <QSettings>
#include <QVBoxLayout>

#define WIN32_LEAN_AND_MEAN
#ifdef Q_OS_WIN
#include <windows.h>
#include <windowsx.h>
#endif

#include "Editor/phone/PhoneLayout.h"
#include "Editor/widgets/TitleBar.h"
#include "services/settings/EditorSettings.h"
#ifdef Q_OS_WIN
#include "Editor/helpers/WindowFrameHitTest.h"
#endif
#include "MainWindow.h"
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
	// Recalculate the non-client area now that WM_NCCALCSIZE is handled.
	HWND hwnd = reinterpret_cast<HWND>(winId());
	SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
		SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

	// nativeEvent below only sees this window's own HWND; native children
	// that cover the caption or the edges hand those points back to it.
	frameChildForwarder = std::make_unique<WindowFrameHitTest::ChildHitForwarder>(this, titleBar, hwnd);
#endif

}

bool MainWindow::nativeEvent(const QByteArray& eventType, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
	if (eventType != QByteArrayLiteral("windows_generic_MSG"))
		return QMainWindow::nativeEvent(eventType, message, result);

	// A second Editor start handing over its files (SingleInstance.h); the
	// stock caption gets these too.
	if (takeForwardedLaunch(message, result))
		return true;

	MSG* msg = static_cast<MSG*>(message);
	if (useCustomFrame && WindowFrameHitTest::handle(this, titleBar, msg, result))
		return true;

#endif
	return QMainWindow::nativeEvent(eventType, message, result);
}
