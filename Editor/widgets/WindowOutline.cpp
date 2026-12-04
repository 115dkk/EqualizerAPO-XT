/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "WindowOutline.h"

#include <QPainter>
#include <QRegion>
#include <QWidget>

#include "Editor/SkinManager.h"

namespace WindowOutline
{
QColor color(const SkinTokens& tokens, bool active)
{
	return QColor(active ? tokens.controlEdge : tokens.borderStrong);
}

void paint(QWidget* window, bool active)
{
	const QColor edge = color(SkinManager::instance()->tokens(), active);
	QPainter painter(window);
	for (const QRect& part : QRegion(window->rect()).subtracted(QRegion(window->contentsRect())))
		painter.fillRect(part, edge);
}
}
