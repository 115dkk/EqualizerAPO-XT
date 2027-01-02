/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The captioned rows of chips the Stage, Dither and SpatialObjects cards
	are made of. Each card kept its own copy of the chip, the row and the
	caption placement, and the sheets repeated every chip rule once per
	chip name; #655 broke the Dither chips' rules while copying them for the
	SpatialObjects card (audit #669 TD-120, TD-167). A card keeps its items,
	their tooltips, its caption texts, its model and the widgets only it has.
*/

#pragma once

#include <QString>

class QGridLayout;
class QHBoxLayout;
class QLabel;
class QToolButton;
class QWidget;
struct FieldCaptionText;

// One card's chip rows in its grid: a caption in the first column and the
// row's chips after it, packed to the left. A phone puts each caption above
// its row and wraps the row onto further lines (PhoneReflow).
class ChipRows
{
public:
	// chipName is the object name every chip of the card keeps; captionName
	// the one its row captions keep.
	ChipRows(QWidget* owner, QGridLayout* grid, const QString& chipName, const QString& captionName);

	// A checkable chip; tip is set when it is not empty. Every chip carries
	// the dynamic property chipRow=true, the one handle the sheets dress
	// chips by (QToolButton[chipRow="true"]), so a rule is written once per
	// sheet and a new chip card needs no sheet change. The object name stays
	// for the code and the gallery that look a card's chips up by it.
	QToolButton* chip(const QString& label, const QString& tip = QString()) const;
	// An empty row for chips.
	static QHBoxLayout* row();
	// A caption in the active skin's register (ISkin::fieldCaption), with the
	// fieldCaption role the sheets dress it by.
	QLabel* caption(const FieldCaptionText& name) const;
	// A caption that shows text as it is.
	QLabel* caption(const QString& text) const;

	// Places a caption and its row on the next grid row, the row spanning
	// span columns on the desktop. The row is closed with a stretch.
	void addRow(QLabel* caption, QHBoxLayout* row, int span = 1);
	void addRow(const FieldCaptionText& name, QHBoxLayout* row, int span = 1);

	// The grid row the next addRow uses, and taking it for something else.
	int nextRow() const { return gridRow; }
	int takeRow() { return gridRow++; }
	bool phone() const { return phoneLayout; }

private:
	QWidget* owner;
	QGridLayout* grid;
	QString chipName;
	QString captionName;
	bool phoneLayout;
	int gridRow = 0;
};
