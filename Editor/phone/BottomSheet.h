/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <functional>

#include <QAbstractButton>
#include <QIcon>
#include <QPixmap>
#include <QPointer>
#include <QWidget>

class QComboBox;
class QLabel;
class QScrollArea;
class QSpinBox;
class QVBoxLayout;

// One entry of a sheet: a full-width row at least
// PhoneLayout::SheetRowHeight tall, painted from the skin's tokens.
class SheetRow : public QAbstractButton
{
	Q_OBJECT
public:
	enum class Trailing { None, Check, Switch, Submenu };
	SheetRow(const QString& text, Trailing trailing, QWidget* parent = nullptr);
	void setDestructive(bool destructive);
	// A second, muted text at the row's right end (a file's date).
	void setDetail(const QString& detail);
	// A second tap target at the row's right end (closing a document from
	// the document list); the row's own tap stays the primary action.
	QAbstractButton* addTrailingButton(const QIcon& icon, const QString& accessibleName);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	Trailing trailing;
	bool destructive = false;
	QString detailText;
	QAbstractButton* trailingButton = nullptr;
};

// Work under way that the sheet reports while it lasts (unpacking a runtime):
// a row's height, its text on the row's line, the share done at its right
// end and a thin bar in the accent along its foot. Not a tap target.
class SheetProgress : public QWidget
{
public:
	explicit SheetProgress(const QString& text, QWidget* parent = nullptr);
	// fraction in [0, 1], or below 0 while the share is not known (no bar
	// fill, no detail); detail is the share as words ("40%").
	void setProgress(double fraction, const QString& detail);
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

protected:
	void paintEvent(QPaintEvent* event) override;

private:
	QString label;
	QString detailText;
	double fraction = -1.0;
};

// A panel anchored to the bottom edge of a window, over a scrim. It is a
// child of the window, not a pop-up, so nothing drawn by the platform or by
// Qt's default pop-ups shows through the skin. It closes on a tap on the
// scrim, on Back or Escape, and when an entry is chosen (switch rows stay
// open: the switch is the answer). It deletes itself once closed.
class BottomSheet : public QWidget
{
	Q_OBJECT
public:
	explicit BottomSheet(QWidget* window);
	void setTitle(const QString& title);
	// A quiet note at the title's right end; empty removes it.
	void setTitleHint(const QString& hint);
	void addSection(const QString& title);
	// A row that runs chosen and closes the sheet. A Check row shows a mark
	// when checked; a Submenu row shows that another sheet follows.
	SheetRow* addRow(const QString& text, std::function<void()> chosen,
		SheetRow::Trailing trailing = SheetRow::Trailing::None, bool checked = false);
	// A row with a switch: a tap flips it, runs toggled with the new state,
	// and leaves the sheet open.
	SheetRow* addSwitch(const QString& text, bool checked, std::function<void(bool)> toggled);
	// A row that runs chosen and closes the sheet only when it returns true
	// (a Save that refuses an empty name).
	SheetRow* addCheckedAction(const QString& text, std::function<bool()> chosen);
	// A paragraph of wrapped text (a message's sentence).
	QLabel* addText(const QString& text);
	// A note that stands where a row would (nothing to list yet, an import
	// that failed): a row's height, its text on the row's line.
	QLabel* addNote(const QString& text);
	// A progress row (SheetProgress) where a row would stand.
	SheetProgress* addProgress(const QString& text);
	// Removes every row, heading and text (a list that rebuilds itself).
	void clearRows();
	// Fits the panel to rows added while the sheet is open.
	void refit();
	// Any widget as a row of the list (the Save as name field).
	void addWidget(QWidget* widget);
	// Opens the sheet and returns once it has closed: the sheet's own event
	// loop, for callers that need the answer before they go on.
	void exec();
	// Replaces the list with one widget that scrolls by itself (the filter
	// picker), given the panel's full width.
	void setContentWidget(QWidget* content);
	// Opens a sheet of choices for a combo box and applies the chosen one
	// (setCurrentIndex, then activated) when the user picks it.
	static BottomSheet* forComboBox(QComboBox* combo);
	// Makes a plain combo box open that sheet instead of Qt's pop-up list,
	// on a tap or on the keys that would open the list.
	static void routeComboBox(QComboBox* combo);
	// Makes a spin box whose values are few (the analysis resolution's powers
	// of two) open a sheet of them on a tap, and drops its step buttons: at a
	// field's height each would be a tap target a few pixels tall.
	static void routeSpinBox(QSpinBox* spin, const QList<int>& values);
	void open();

	QWidget* panel() const
	{
		return panelWidget;
	}

public slots:
	void dismiss();

signals:
	void dismissed();

protected:
	bool event(QEvent* event) override;
	void paintEvent(QPaintEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	void layoutPanel();

	// The panel's padding above its title and below its content, over the
	// system bars' inset at the bottom.
	static constexpr int PanelPadding = 8;
	QPointer<QWidget> host;
	QWidget* panelWidget = nullptr;
	QVBoxLayout* panelLayout = nullptr;
	QWidget* titleLabel = nullptr;
	QScrollArea* scroll = nullptr;
	QWidget* list = nullptr;
	QVBoxLayout* listLayout = nullptr;
	QWidget* contentWidget = nullptr;
	// The window as it was when the sheet opened, which the sheet paints
	// under its dim (paintEvent). Null when the window has changed size since.
	QPixmap backdrop;
	bool closing = false;
};
