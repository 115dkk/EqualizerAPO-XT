/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QList>

class QBoxLayout;
class QGridLayout;
class QWidget;

// How card editors fit a phone's width: rows that wrap or stack, never
// widgets scaled down or text set smaller (docs/PhoneLayout.md). Every
// helper does nothing unless cards() is true, so the desktop and the
// Heritage presentation (whose legacy rows are frozen) keep their layouts.
namespace PhoneReflow
{
// True when the phone shell is active and the list draws cards.
bool cards();

// Moves the widgets of row into a new widget that lays them out left to
// right and wraps them onto further lines, and returns it for the caller to
// add where the row would have gone. Spacers and stretches are dropped.
// Outside phone cards it returns nullptr and leaves row alone.
QWidget* wrap(QBoxLayout* row, QWidget* parent, int horizontalSpacing = 12, int verticalSpacing = 10);
// The same for a widget whose own layout is a row.
void wrapInPlace(QWidget* host, int horizontalSpacing = 12, int verticalSpacing = 10);

// One widget's place in a regridded layout.
struct Cell
{
	QWidget* widget = nullptr;
	int row = 0;
	int column = 0;
	int rowSpan = 1;
	int columnSpan = 1;
};
// Empties grid (spacers are deleted, widgets kept) and puts the given
// widgets back at the given places. Widgets not listed stay where Qt keeps
// a widget taken out of its layout: unplaced, so the caller hides them.
void regrid(QGridLayout* grid, const QList<Cell>& cells);
// Replaces host's own layout (a row) with a grid holding the given cells.
void regridInPlace(QWidget* host, const QList<Cell>& cells);
}
