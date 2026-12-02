/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QAbstractButton>
#include <QPointer>
#include <QWidget>

#include "ProcessingControl.h"

class QAction;
class QLabel;

// A 48 x 48 tap target with one glyph, painted from the skin's tokens.
class PhoneIconButton : public QAbstractButton
{
	Q_OBJECT
public:
	explicit PhoneIconButton(QWidget* parent = nullptr);
	QSize sizeHint() const override;
	// Mirrors an action: enabled state and tooltip follow it, a tap triggers
	// it. The action stays the single source.
	void follow(QAction* action);

protected:
	void paintEvent(QPaintEvent* event) override;
};

// The document name in the app bar. It elides in the middle; it is a button
// only while there is a list of documents to open.
class PhoneTitleButton : public QAbstractButton
{
	Q_OBJECT
public:
	explicit PhoneTitleButton(QWidget* parent = nullptr);
	void setMenuAvailable(bool available);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	bool menuAvailable = false;
};

// The processing switch: a pill reading Off, Starting... or On.
class ProcessingToggle : public QAbstractButton
{
	Q_OBJECT
public:
	explicit ProcessingToggle(ProcessingControl* control, QWidget* parent = nullptr);
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	void sync();
	QString label() const;

	QPointer<ProcessingControl> control;
};

// The phone shell's top bar: document name, undo, redo, processing, menu.
class PhoneAppBar : public QWidget
{
	Q_OBJECT
public:
	PhoneAppBar(ProcessingControl* control, QAction* undo, QAction* redo, QWidget* parent = nullptr);
	void setDocumentTitle(const QString& title, bool several);
	// Below 400 px undo and redo leave the bar for the menu sheet, so the
	// document name keeps their width.
	bool editInMenu() const;

signals:
	void documentsRequested();
	void menuRequested();

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	void dressIcons();

	PhoneTitleButton* title = nullptr;
	PhoneIconButton* undoButton = nullptr;
	PhoneIconButton* redoButton = nullptr;
	PhoneIconButton* overflowButton = nullptr;
	ProcessingToggle* processing = nullptr;
};

// The one line under the app bar while processing needs the user. It exists
// only while the state lasts; its sentence never repeats its button.
class ProcessingBanner : public QWidget
{
	Q_OBJECT
public:
	explicit ProcessingBanner(ProcessingControl* control, QWidget* parent = nullptr);
	QSize sizeHint() const override;
	bool hasHeightForWidth() const override;
	int heightForWidth(int width) const override;

signals:
	// The two states whose cure lives outside the Editor (installing or
	// starting Shizuku); wired by the Android integration.
	void setUpShizukuRequested();
	void openShizukuRequested();

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	void sync();
	void act();
	void placeButton();

	QPointer<ProcessingControl> control;
	QString sentence;
	QAbstractButton* button = nullptr;
};
