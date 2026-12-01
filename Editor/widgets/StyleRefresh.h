/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The one stylesheet refresh every restyled widget goes through. It lives
	outside the skin headers so that non-skin sources (MainWindow parts, the
	shared card editors, CommandRowFrame) can use it without including a skin
	header; SkinPaint.h includes it for the skin TUs (audit #467 TD-49).
*/

#pragma once

#include <QCoreApplication>
#include <QEvent>
#include <QStyle>
#include <QWidget>

// Re-evaluate a widget's stylesheet after one of its dynamic properties
// changed. Rules keyed on a widget's own property re-resolve only when it is
// polished again, and the skin views' base classes repolish only the view
// itself, not the children whose properties applyState sets.
inline void repolish(QWidget* widget)
{
	if (widget == nullptr)
		return;

	widget->style()->unpolish(widget);
	widget->style()->polish(widget);
	widget->update();
}

// Gives a widget a new object name after it may already have been polished,
// and makes the rules written for that name take hold at once. The stylesheet
// style keeps what it worked out for a widget under its old name; a widget in
// a laid-out form is polished as soon as the form is measured, long before it
// is shown. Polishing again picks the new rules, and the style-change event
// and geometry update are what a stylesheet switch sends on top of that: they
// make the widget drop the size it remembered under the old rules. Without
// them a renamed field keeps the old rules' height until the next skin switch.
inline void renameForStyle(QWidget* widget, const QString& name)
{
	if (widget == nullptr)
		return;

	widget->setObjectName(name);
	widget->style()->unpolish(widget);
	widget->style()->polish(widget);
	QEvent styleChange(QEvent::StyleChange);
	QCoreApplication::sendEvent(widget, &styleChange);
	widget->update();
	widget->updateGeometry();
}
