/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QScreen>
#include <QScrollArea>
#include <QVBoxLayout>

#include <cmath>

#include "LiveprogFilterGUIDialog.h"

using std::make_pair;
using std::pair;
using std::vector;

LiveprogFilterGUIDialog::LiveprogFilterGUIDialog(const LiveprogScriptInfo& scriptInfo,
	const vector<pair<std::wstring, double>>& parameterValues, QWidget* parent)
	: QDialog(parent), scriptInfo(scriptInfo)
{
	setWindowTitle(QString::fromStdWString(scriptInfo.name));
	setModal(true);

	auto* layout = new QVBoxLayout(this);

	// The parameter rows scroll when a script declares more of them than a
	// screen holds; the buttons stay below the scroll area.
	auto* content = new QWidget(this);
	auto* formLayout = new QFormLayout(content);
	formLayout->setLabelAlignment(Qt::AlignRight);

	for (const LiveprogParameter& parameter : scriptInfo.parameters)
	{
		const double value = [&parameter, &parameterValues] {
			for (const pair<std::wstring, double>& entry : parameterValues)
			{
				if (entry.first == parameter.key)
					return entry.second;
			}
			return parameter.value;
		}();

		const QString label = QString::fromStdWString(parameter.description);
		if (parameter.isList)
		{
			auto* comboBox = new QComboBox(content);
			for (const std::wstring& option : parameter.listOptions)
				comboBox->addItem(QString::fromStdWString(option));
			const int index = qBound(0, (int)value, comboBox->count() - 1);
			comboBox->setCurrentIndex(index);
			comboBox->setToolTip(QString::fromStdWString(parameter.key));
			formLayout->addRow(label + ":", comboBox);
			listEditors.emplace_back(parameter.key, comboBox);
		}
		else
		{
			auto* spinBox = new QDoubleSpinBox(content);
			spinBox->setRange(parameter.minimum, parameter.maximum);
			// Decimals that match the step: a step of 0.01 gets two decimals,
			// a step of 0.0001 gets four, so a click never rounds the value
			// the spin box shows away from what it holds.
			int decimals = 2;
			if (parameter.step > 0.0 && parameter.step < 0.1)
				decimals = qBound(2, (int)std::ceil(-std::log10(parameter.step)) + 1, 6);
			spinBox->setDecimals(decimals);
			spinBox->setSingleStep(parameter.step > 0.0 ? parameter.step : 0.1);
			spinBox->setValue(value);
			spinBox->setToolTip(QString::fromStdWString(parameter.key));
			formLayout->addRow(label + ":", spinBox);
			spinEditors.emplace_back(parameter.key, spinBox);
		}
	}

	auto* scrollArea = new QScrollArea(this);
	scrollArea->setWidget(content);
	scrollArea->setWidgetResizable(true);
	scrollArea->setFrameShape(QFrame::NoFrame);
	layout->addWidget(scrollArea, 1);

	auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttonBox);

	// Auto-size the dialog to fit the content, bounded by the available
	// screen area.
	const QRect availableRect = screen() != nullptr
		? screen()->availableGeometry()
		: QGuiApplication::primaryScreen()->availableGeometry();
	const QSize contentHint = content->sizeHint();
	int width = qMax(450, contentHint.width() + 60);
	width = qMin(width, availableRect.width() * 3 / 4);
	int height = qMin(contentHint.height() + 80, availableRect.height() * 4 / 5);
	resize(qMax(width, 450), qMax(height, 240));
}

vector<pair<std::wstring, double>> LiveprogFilterGUIDialog::getValues() const
{
	vector<pair<std::wstring, double>> result;
	result.reserve(spinEditors.size() + listEditors.size());
	for (const auto& editor : spinEditors)
		result.emplace_back(editor.first, editor.second->value());
	for (const auto& editor : listEditors)
		result.emplace_back(editor.first, (double)editor.second->currentIndex());
	return result;
}
