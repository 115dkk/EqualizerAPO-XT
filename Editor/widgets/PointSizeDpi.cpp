/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "PointSizeDpi.h"

#include <QApplication>
#include <QEvent>
#include <QWidget>

namespace
{
/*
	The dynamic properties _q_customDpiX and _q_customDpiY are what Qt
	Designer's device profiles use; they are not documented. QWidget::event
	stores them in the widget's extra data and resolves its font again
	(qtbase src/widgets/kernel/qwidget.cpp, QEvent::DynamicPropertyChange),
	and QWidget::metric walks the parent chain for them when it answers
	PdmDpiX and PdmDpiY (the same file). Should a Qt version drop them, the
	phone goes back to resolving point sizes at its screen's DPI and its
	render at 72 DPI no longer matches the one at 96 (docs/PhoneLayout.md).

	QEvent::Create is sent at the end of QWidgetPrivate::init, before a
	subclass constructor creates any child, so every child resolves its font
	under the root's DPI from the start. Children whose fonts were resolved
	earlier are not reliably updated once the application has a style sheet,
	which rules out Polish and Show.
*/
class RootDpiFilter : public QObject
{
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		if (event->type() != QEvent::Create)
			return false;
		auto* widget = qobject_cast<QWidget*>(watched);
		if (widget != nullptr && widget->parentWidget() == nullptr)
		{
			widget->setProperty("_q_customDpiX", 96);
			widget->setProperty("_q_customDpiY", 96);
		}
		return false;
	}
};
}

namespace PointSizeDpi
{
void install(QApplication& application)
{
	application.installEventFilter(new RootDpiFilter(&application));
}
}
