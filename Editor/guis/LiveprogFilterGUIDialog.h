/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QDialog>

#include "filters/liveprog/LiveprogScript.h"

#include <utility>
#include <vector>

class QComboBox;
class QDoubleSpinBox;

// The parameter editor behind the "Parameters..." button: one row per
// parameter the script's header declares, a spin box for a ranged parameter
// and a combo box for a list one.
class LiveprogFilterGUIDialog : public QDialog
{
	Q_OBJECT

public:
	explicit LiveprogFilterGUIDialog(const LiveprogScriptInfo& scriptInfo,
		const std::vector<std::pair<std::wstring, double>>& parameterValues, QWidget* parent = nullptr);

	std::vector<std::pair<std::wstring, double>> getValues() const;

private:
	const LiveprogScriptInfo& scriptInfo;
	std::vector<std::pair<std::wstring, QDoubleSpinBox*>> spinEditors;
	std::vector<std::pair<std::wstring, QComboBox*>> listEditors;
};
