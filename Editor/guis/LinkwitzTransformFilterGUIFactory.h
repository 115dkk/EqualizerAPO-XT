/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "Editor/IFilterGUIFactory.h"

class LinkwitzTransformFilterGUIFactory : public IFilterGUIFactory
{
	Q_OBJECT

public:
	explicit LinkwitzTransformFilterGUIFactory();
	~LinkwitzTransformFilterGUIFactory() override;
	IFilterGUI* createFilterGUI(QString& command, QString& parameters) override;
};
