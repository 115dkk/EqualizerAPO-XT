/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "Editor/IFilterGUIFactory.h"

class FilterTable;

class LiveprogFilterGUIFactory : public IFilterGUIFactory
{
	Q_OBJECT

public:
	explicit LiveprogFilterGUIFactory() = default;
	~LiveprogFilterGUIFactory() override = default;
	void initialize(FilterTable* filterTable) override { this->filterTable = filterTable; }
	IFilterGUI* createFilterGUI(QString& command, QString& parameters) override;

private:
	FilterTable* filterTable = nullptr;
};
