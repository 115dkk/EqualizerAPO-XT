/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "Editor/IFilterGUI.h"
#include "DitherCardModel.h"

class QButtonGroup;
class QToolButton;

// Modern card body for a "Dither:" line: one row of exclusive chips for the
// algorithm (Off, TPDF, NJAD, Naturalize) and one for the depth (Auto, 16 bit,
// 24 bit, plus the line's own depth when it names another), drawn as the
// Stage card's chips in every skin, and one muted line saying where the
// engine runs it. The engine applies the last Dither line once, after every
// other filter, wherever the line stands, so the card has no channel or
// position controls. The depth row is greyed while Off is selected.
class DitherCardEditor : public IFilterGUI
{
	Q_OBJECT

public:
	explicit DitherCardEditor(const QString& parameters, QWidget* parent = nullptr);

	void store(QString& command, QString& parameters) override;

private:
	void algorithmClicked(int id);
	void depthClicked(int id);
	void syncDepthRow();

	DitherCardModel model;
	QButtonGroup* algorithmGroup = nullptr;
	QButtonGroup* depthGroup = nullptr;
	// The chip for a depth outside Auto/16/24 that the line wrote; nullptr
	// when there is none or another depth was chosen.
	QToolButton* writtenDepthChip = nullptr;
};
