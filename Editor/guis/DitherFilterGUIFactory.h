/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "Editor/IFilterGUIFactory.h"

// The Legacy editor's Dither row (#597). The modern card path opens its own
// card (DitherCardEditor) before the legacy chain is asked.
class DitherFilterGUIFactory : public IFilterGUIFactory
{
	Q_OBJECT

public:
	IFilterGUI* createFilterGUI(QString& command, QString& parameters) override;
};
