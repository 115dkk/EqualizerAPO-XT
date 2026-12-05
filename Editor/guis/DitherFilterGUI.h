/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The Dither line in the Legacy editor (#597): the algorithm and the depth
	in two drop-down lists, the classic editor's own controls, with no chips
	and no skin. Until this the Legacy editor showed a Dither line as raw
	text with nothing to pick.

	The state is DitherCardModel, the model behind the modern card, so the
	two read and write the same lines: an Off line shows Off, an entry that
	cannot be picked, with its depth greyed, a depth outside Auto/16/24 stays offered
	until another one is picked, and a line the engine refuses shows the
	engine's message. The strings are the card's, looked up in the card's
	translation contexts, so the row needs no translations of its own.
*/

#pragma once

#include "Editor/IFilterGUI.h"
#include "Editor/widgets/cards/DitherCardModel.h"

class QComboBox;
class QLabel;

class DitherFilterGUI : public IFilterGUI
{
	Q_OBJECT

public:
	explicit DitherFilterGUI(const QString& parameters);

	void store(QString& command, QString& parameters) override;

private:
	void algorithmActivated(int index);
	void depthActivated(int index);
	// Refills the depth list from the model: its choices, the checked one and
	// whether the row applies at all.
	void fillDepths();
	void commit();

	DitherCardModel model;
	// The parameters as the line had them, stored back unchanged until a pick:
	// the row's power switch also stores, and must not rewrite a line (a
	// refused "TPDF 40" would come back as "TPDF auto").
	QString originalParameters;
	bool picked = false;
	QComboBox* algorithmBox = nullptr;
	QComboBox* depthBox = nullptr;
	QLabel* validation = nullptr;
};
