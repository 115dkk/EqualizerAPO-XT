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

#include "Editor/phone/PhoneReflow.h"
#include "filters/loudnessCorrection/LoudnessCorrectionCommand.h"
#include "LoudnessCorrectionFilterGUIDialog.h"
#include "LoudnessCorrectionFilterGUI.h"
#include "ui_LoudnessCorrectionFilterGUI.h"

LoudnessCorrectionFilterGUI::LoudnessCorrectionFilterGUI(const LoudnessCorrectionCommand& cmd)
	: IFilterGUI(),
	ui(std::make_unique<Ui::LoudnessCorrectionFilterGUI>())
{
	ui->setupUi(this);

	ui->refLevelDial->setFixedSize(QSize(100, 66));
	ui->refOffsetDial->setFixedSize(QSize(100, 66));
	ui->attDial->setFixedSize(QSize(100, 66));
	// A phone card stacks the three settings, each knob beside its caption
	// and value, with the calibration under them (the Heritage rows keep the
	// .ui grid).
	PhoneReflow::regrid(ui->gridLayout, {
		{ ui->label, 0, 0, 1, 2 }, { ui->label_2, 1, 0, 1, 2 },
		{ ui->refLevelDial, 2, 0, 2, 1 }, { ui->refLevelLabel, 2, 1 }, { ui->refLevelSpinBox, 3, 1 },
		{ ui->refOffsetDial, 4, 0, 2, 1 }, { ui->refOffsetLabel, 4, 1 }, { ui->refOffsetSpinBox, 5, 1 },
		{ ui->attDial, 6, 0, 2, 1 }, { ui->attLabel, 6, 1 }, { ui->attSpinBox, 7, 1 } });
	if (PhoneReflow::cards())
	{
		ui->gridLayout->setColumnStretch(1, 1);
		// Calibration needs its dialog, which the POSIX build leaves out, and
		// the master volume is its read-out; on a phone neither can do
		// anything, so neither is shown. The shaping section has no room on a
		// card either, so the line keeps its defaults there.
		for (QWidget* widget : { static_cast<QWidget*>(ui->calibrateButton), static_cast<QWidget*>(ui->volumeLabel),
			static_cast<QWidget*>(ui->volumeSpinBox), static_cast<QWidget*>(ui->moreButton),
			static_cast<QWidget*>(ui->shapingWidget) })
			widget->hide();
	}

	ui->refLevelSpinBox->setValue(static_cast<int>(cmd.referenceLevel));
	ui->refOffsetSpinBox->setValue(static_cast<int>(cmd.referenceOffset));
	ui->attSpinBox->setValue(cmd.attenuation);

	ui->lowShelfFreqSpinBox->setValue(cmd.lowShelfFreq);
	ui->lowShelfSlopeSpinBox->setValue(cmd.lowShelfSlope);
	ui->lowShelfGainRatioSpinBox->setValue(cmd.lowShelfGainRatio);
	ui->highShelfFreqSpinBox->setValue(cmd.highShelfFreq);
	ui->highShelfSlopeSpinBox->setValue(cmd.highShelfSlope);
	ui->highShelfGainRatioSpinBox->setValue(cmd.highShelfGainRatio);
	ui->subsonicGroup->setChecked(cmd.subsonicState);
	ui->subsonicCutoffSpinBox->setValue(cmd.subsonicCutoff);
	ui->subsonicOrderSpinBox->setValue(cmd.subsonicOrder);
	ui->subsonicQSpinBox->setValue(cmd.subsonicQ);

	for (QDoubleSpinBox* box : { static_cast<QDoubleSpinBox*>(ui->lowShelfFreqSpinBox),
		static_cast<QDoubleSpinBox*>(ui->lowShelfSlopeSpinBox),
		static_cast<QDoubleSpinBox*>(ui->lowShelfGainRatioSpinBox),
		static_cast<QDoubleSpinBox*>(ui->highShelfFreqSpinBox),
		static_cast<QDoubleSpinBox*>(ui->highShelfSlopeSpinBox),
		static_cast<QDoubleSpinBox*>(ui->highShelfGainRatioSpinBox),
		static_cast<QDoubleSpinBox*>(ui->subsonicCutoffSpinBox),
		static_cast<QDoubleSpinBox*>(ui->subsonicQSpinBox) })
		connect(box, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
			&LoudnessCorrectionFilterGUI::shapingChanged);
	connect(ui->subsonicOrderSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
		&LoudnessCorrectionFilterGUI::shapingChanged);
	connect(ui->subsonicGroup, &QGroupBox::toggled, this, &LoudnessCorrectionFilterGUI::shapingChanged);

#ifdef Q_OS_WIN
	connect(&timer, SIGNAL(timeout()), this, SLOT(updateVolume()));
	timer.start(10);
#else
	ui->calibrateButton->setEnabled(false);
#endif
}

LoudnessCorrectionFilterGUI::~LoudnessCorrectionFilterGUI() = default;

void LoudnessCorrectionFilterGUI::store(QString& command, QString& parameters)
{
	command = "LoudnessCorrection";

	LoudnessCorrectionCommand cmd;
	cmd.state = state;
	cmd.referenceLevel = static_cast<float>(ui->refLevelSpinBox->value());
	cmd.referenceOffset = static_cast<float>(ui->refOffsetSpinBox->value());
	cmd.attenuation = static_cast<float>(ui->attSpinBox->value());
	cmd.lowShelfFreq = ui->lowShelfFreqSpinBox->value();
	cmd.lowShelfSlope = ui->lowShelfSlopeSpinBox->value();
	cmd.lowShelfGainRatio = ui->lowShelfGainRatioSpinBox->value();
	cmd.highShelfFreq = ui->highShelfFreqSpinBox->value();
	cmd.highShelfSlope = ui->highShelfSlopeSpinBox->value();
	cmd.highShelfGainRatio = ui->highShelfGainRatioSpinBox->value();
	cmd.subsonicState = ui->subsonicGroup->isChecked();
	cmd.subsonicCutoff = ui->subsonicCutoffSpinBox->value();
	cmd.subsonicOrder = ui->subsonicOrderSpinBox->value();
	cmd.subsonicQ = ui->subsonicQSpinBox->value();
	parameters = QString::fromStdWString(cmd.serialize());
}

void LoudnessCorrectionFilterGUI::on_refLevelSpinBox_valueChanged(int value)
{
	emit updateModel();
}

void LoudnessCorrectionFilterGUI::on_refOffsetSpinBox_valueChanged(int value)
{
	emit updateModel();
}

void LoudnessCorrectionFilterGUI::on_attDial_valueChanged(int value)
{
	ui->attSpinBox->setValue(value / 100.0);
}

void LoudnessCorrectionFilterGUI::on_attSpinBox_valueChanged(double value)
{
	bool previousValue = ui->attDial->blockSignals(true);
	ui->attDial->setValue(round(value * 100.0));
	ui->attDial->blockSignals(previousValue);

	emit updateModel();
}

void LoudnessCorrectionFilterGUI::on_moreButton_toggled(bool checked)
{
	ui->shapingWidget->setVisible(checked);
}

void LoudnessCorrectionFilterGUI::shapingChanged()
{
	emit updateModel();
}

#ifdef Q_OS_WIN
void LoudnessCorrectionFilterGUI::on_calibrateButton_clicked()
{
	state = false;
	emit updateModel();

	LoudnessCorrectionFilterGUIDialog dialog;
	if (dialog.exec() == QDialog::Accepted)
	{
		updateVolume();
		double refLevel = 75.0 - dialog.getMeasuredLevel() + lastVolume;
		ui->refLevelSpinBox->setValue(refLevel);
	}

	state = true;
	emit updateModel();
}

#endif

void LoudnessCorrectionFilterGUI::updateVolume()
{
#ifdef Q_OS_WIN
	double volume;
	HRESULT res = volumeController.getVolume(volume);

	if (SUCCEEDED(res) && volume != lastVolume)
	{
		ui->volumeSpinBox->setValue(volume);
		lastVolume = volume;
	}
#endif
}
