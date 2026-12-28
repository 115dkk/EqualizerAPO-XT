/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QString>
#include <QWidget>

#include "Editor/IFilterGUI.h"
#include "filters/liveprog/LiveprogScript.h"

#include <utility>
#include <vector>

class QLabel;
class QPushButton;

class LiveprogFilterGUI : public IFilterGUI
{
	Q_OBJECT

public:
	explicit LiveprogFilterGUI(const QString& configPath, const QString& path,
		const std::vector<std::pair<std::wstring, double>>& parameterValues);
	~LiveprogFilterGUI() override;

	void store(QString& command, QString& parameters) override;

private slots:
	void onBrowse();
	void onParams();

private:
	double parameterValue(const std::wstring& key, double fallback) const;
	void updateLabels();
	QString absoluteScriptPath() const;

	QString configPath;
	QString pathText; // the script reference as the config line writes it
	QLabel* nameLabel = nullptr;
	QLabel* descLabel = nullptr;
	QPushButton* paramsButton = nullptr;
	LiveprogScriptInfo scriptInfo;
	std::vector<std::pair<std::wstring, double>> parameterValues;
};
