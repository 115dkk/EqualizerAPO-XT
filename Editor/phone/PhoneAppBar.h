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

// A word to tap, outlined in the accent in a 48 px tall target: the banner's
// action, and the way on from a plug-in editor that did not open.
class PhoneTextButton : public QAbstractButton
{
	Q_OBJECT
public:
	explicit PhoneTextButton(QWidget* parent = nullptr);
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;
};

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
	// A dot in the accent at the glyph's upper right: something behind the
	// button waits for the user (an update to install).
	void setBadge(bool on);

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	bool badge = false;
};

// Where the user is, at the leading end of the app bar. At home (the
// configuration folder's config.txt, the file the engine reads) it is the
// app's name and does nothing. In any other file it is that file's name
// behind an arrow, and a tap goes back to the file under it. A dot after
// the name stands for unsaved changes.
class PhoneTitleButton : public QAbstractButton
{
	Q_OBJECT
public:
	explicit PhoneTitleButton(QWidget* parent = nullptr);
	// way: a tap leads somewhere (the arrow is drawn, the button is enabled).
	void setLocation(const QString& name, bool way, bool unsaved);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	bool wayBack = false;
	bool unsavedChanges = false;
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

// The phone shell's top bar: where the user is, undo, redo, processing, menu.
class PhoneAppBar : public QWidget
{
	Q_OBJECT
public:
	PhoneAppBar(ProcessingControl* control, QAction* undo, QAction* redo, QWidget* parent = nullptr);
	// Home: the app's name stands for config.txt.
	void showHome(bool unsaved);
	// Any other file: its name, and (with wayBack) the arrow back to the
	// file under it.
	void showFile(const QString& name, bool wayBack, bool unsaved);
	// Below 400 px undo and redo leave the bar for the menu sheet, so the
	// name keeps their width.
	bool editInMenu() const;
	// The menu button's dot (PhoneIconButton::setBadge); note is what the
	// dot stands for, read out with the button's name.
	void setMenuBadge(bool on, const QString& note);

signals:
	void upRequested();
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
