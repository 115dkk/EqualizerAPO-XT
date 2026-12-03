/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneLayout.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWidget>
#include <QWindow>

namespace
{
bool previewActive = false;
int previewBottomInset = 0;
}

namespace PhoneLayout
{
bool active()
{
#ifdef Q_OS_ANDROID
	constexpr bool android = true;
#else
	constexpr bool android = false;
#endif
	return android || previewActive;
}

void setPreviewActive(bool active)
{
	previewActive = active;
}

bool narrow(const QWidget* widget)
{
	const QWidget* window = widget != nullptr ? widget->window() : nullptr;
	int width = window != nullptr ? window->width() : 0;
	if (width <= 0)
	{
		const QScreen* screen = QGuiApplication::primaryScreen();
		width = screen != nullptr ? screen->availableGeometry().width() : 0;
	}
	return width > 0 && width < RowsMinimumWidth;
}

int bottomInset(const QWidget* widget)
{
	if (previewBottomInset > 0)
		return previewBottomInset;
	const QWidget* window = widget != nullptr ? widget->window() : nullptr;
	const QWindow* handle = window != nullptr ? window->windowHandle() : nullptr;
	return handle != nullptr ? qMax(0, handle->safeAreaMargins().bottom()) : 0;
}

void setPreviewBottomInset(int inset)
{
	previewBottomInset = qMax(0, inset);
}
}
