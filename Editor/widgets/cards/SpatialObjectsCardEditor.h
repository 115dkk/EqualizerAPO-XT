/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "Editor/IFilterGUI.h"
#include "SpatialObjectsCardModel.h"

class FilterTable;
class QAbstractButton;
class QButtonGroup;
class QLabel;
class QToolButton;
class SpatialFieldView;

// Modern card body for a "SpatialObjects:" line: the speaker layout the
// objects are rendered to as one row of exclusive chips (5.1 to 9.1.6, plus
// a chip for speakers the line wrote itself), the low-end correction as a
// second row, and beside them the field: the listener from above with the
// layout's speakers and the objects the engine is rendering on the selected
// device right now. The chips are the Stage card's chips in every skin and
// the rows are named in the skin's register (ISkin::fieldCaption); the
// field is painted by the skin (ISkin::paintSpatialField).
//
// What the engine is doing is said once, under the rows: how many objects
// arrive, or why none are rendered. Levels the line sets (Gain, Bed,
// Objects) have no control here; a line that sets one says so on its own
// line, so the card does not hide what the file says, and keeps it.
class SpatialObjectsCardEditor : public IFilterGUI
{
	Q_OBJECT

public:
	SpatialObjectsCardEditor(FilterTable* table, const QString& parameters, QWidget* parent = nullptr);

	void store(QString& command, QString& parameters) override;

	// The field, for the gates to feed a fixed picture.
	SpatialFieldView* fieldView() const { return field; }

	// The gallery has no engine to read. Once this is called, every card
	// built afterwards shows a fixed picture chosen by its line, so the same
	// rows render the same pixels on every run: objects in motion for 7.1.4
	// and 9.1.6, nothing arriving for 5.1, and Windows playing the sound
	// itself for written speakers.
	static void useGalleryPictures();

protected:
	void changeEvent(QEvent* event) override;

private:
	void layoutClicked(QAbstractButton* chip);
	void lowEndClicked(QAbstractButton* chip);
	void syncField();
	void syncStatus();
	void commit();

	SpatialObjectsCardModel model;
	QButtonGroup* layoutGroup = nullptr;
	QButtonGroup* lowEndGroup = nullptr;
	// The chip for speakers the line wrote itself; nullptr once a named
	// layout was chosen or when there were none.
	QToolButton* writtenLayoutChip = nullptr;
	QLabel* levels = nullptr;
	QLabel* status = nullptr;
	// The engine's message for a line it refuses, or why the engine renders
	// nothing; hidden when there is nothing wrong.
	QLabel* validation = nullptr;
	SpatialFieldView* field = nullptr;
};
