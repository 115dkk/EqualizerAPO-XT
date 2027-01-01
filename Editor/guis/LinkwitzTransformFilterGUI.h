/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "Editor/IFilterGUI.h"

class QDoubleSpinBox;
class QLabel;

class LinkwitzTransformFilterGUI : public IFilterGUI
{
	Q_OBJECT

public:
	explicit LinkwitzTransformFilterGUI(double f0, double q0, double fp, double qp);
	~LinkwitzTransformFilterGUI();
	void store(QString& command, QString& parameters) override;

private slots:
	void onChanged();

private:
	void updateHint();

	QDoubleSpinBox* f0SpinBox;
	QDoubleSpinBox* q0SpinBox;
	QDoubleSpinBox* fpSpinBox;
	QDoubleSpinBox* qpSpinBox;
	QLabel* hintLabel;
};
