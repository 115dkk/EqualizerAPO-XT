/*
    This file is part of Equalizer APO, a system-wide equalizer.
    Copyright (C) 2017  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <memory>

#include <QTimer>

#include "Editor/IFilterGUI.h"
#ifdef Q_OS_WIN
#include "filters/loudnessCorrection/VolumeController.h"
#endif

namespace Ui {
class LoudnessCorrectionFilterGUI;
}

class LoudnessCorrectionFilterGUI : public IFilterGUI
{
	Q_OBJECT

public:
	explicit LoudnessCorrectionFilterGUI(double refLevel, double refOffset, double att);
	~LoudnessCorrectionFilterGUI();

	void store(QString& command, QString& parameters) override;

private slots:
	void on_refLevelSpinBox_valueChanged(int arg1);
	void on_refOffsetSpinBox_valueChanged(int arg1);
	void on_attDial_valueChanged(int value);
	void on_attSpinBox_valueChanged(double arg1);
#ifdef Q_OS_WIN
	void on_calibrateButton_clicked();
#endif
	void updateVolume();

private:
	std::unique_ptr<Ui::LoudnessCorrectionFilterGUI> ui;
	bool state = true;
	// Enter in a spin box reports its value again; only another value is an
	// edit of the line.
	int previousRefLevel = 0;
	int previousRefOffset = 0;
	double previousAttenuation = 1.0;
	QTimer timer;
#ifdef Q_OS_WIN
	VolumeController volumeController;
#endif
	double lastVolume = -1;
};
