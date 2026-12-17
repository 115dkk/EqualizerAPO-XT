/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The gallery's check of what a skin promises about its controls
	(ISkin::controlContract): every capture the gallery saves is measured on
	its pixels, so a promise holds in every registered scene without the
	scenes being listed here.
*/

#pragma once

#include <QList>
#include <QRect>
#include <QString>

#include "Editor/FilterTable.h"

class QImage;
class QWidget;

namespace SkinGalleryDetail
{
// One outlined part of a capture: a cap, chip, combo (and its drop-down
// edge), field, spin box, check-box or radio indicator, or a cap a routing
// view paints. rect is in the coordinates of the widget the part was
// collected under.
struct OutlinedPart
{
	QWidget* widget = nullptr;
	// Widget class name, or "QComboBox::drop-down", "QCheckBox::indicator",
	// "QRadioButton::indicator", "PaintedCap".
	QString cls;
	QString name;
	// The widget's dynamic bool and string properties, "name=value,...".
	QString props;
	// Space-separated: enabled or disabled, then checked, down, hover, focus.
	QString state;
	QRect rect;
	// Checked, pressed, hovered (enabled) or holding the keyboard focus.
	bool lit = false;
	// Inside a QFrame#FilterCardRow: the filter list.
	bool inList = false;
	// An ancestor between the part and the root cuts it.
	bool clipped = false;
};

// Every visible outlined part under root, root included.
QList<OutlinedPart> collectOutlinedParts(QWidget* root);

// Measures the active skin's control contract on one saved capture: image
// is grabbed's grab. Prints one "SkinGallery:" line per failing part and one
// summary line per capture, appends every measured side to the file named by
// EAPO_GALLERY_OUTLINE_REPORT, and returns the number of failing parts. A
// skin that promises nothing returns 0 without measuring, and so does a
// capture that is not at device pixel ratio 1 (the levels are defined on 1:1
// pixels; one line says that nothing was checked).
int checkControlOutlines(QWidget* grabbed, const QImage& image, const QString& skinId, const QString& mode,
	const QString& scene, const QString& state);

// A chosen chip is told apart from the others by its fill: in every chip
// group of the capture (the chips of one QButtonGroup) that holds a checked
// and an unchecked chip, both enabled and neither hovered, pressed nor
// focused, the median fill inside the outline of each checked chip differs
// from each unchecked chip's by at least the outline check's failure level,
// and stands further off the card face (the gaps between side-by-side
// chips) than the unchecked chip's: the chosen chip is the lit one. Runs for
// every skin. Prints one "SkinGallery:" line per failing pair and returns
// their number (audit #669 TD-120: Studio dark gave the unchosen Dither chips
// the pressed fill, brighter than the chosen one, and the gallery passed).
int checkChosenChipFill(QWidget* grabbed, const QImage& image, const QString& skinId, const QString& mode,
	const QString& scene, const QString& state);

// Keyboard focus lights a cap's outline: for one instance of each focusable
// cap class in the gallery rows, the outline with the focus differs from the
// resting outline by at least the review level on all four sides. Runs only
// for a skin that promises closed outlines; writes no capture. Returns the
// number of failing classes. renderMode builds the rows as cards or, for a
// skin that draws them, as Modern rows; the report lines name which.
int checkFocusLightsOutlines(const QString& configPath, const QString& skinId, const QString& mode,
	FilterTable::RenderMode renderMode = FilterTable::ModernCards);
}
