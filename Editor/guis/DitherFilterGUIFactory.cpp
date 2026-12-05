/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "DitherFilterGUI.h"
#include "DitherFilterGUIFactory.h"
#include "../FilterGUIFactoryRegistry.h"

REGISTER_FILTER_GUI_FACTORY(FilterGUIFactoryOrder::Dither, DitherFilterGUIFactory)

IFilterGUI* DitherFilterGUIFactory::createFilterGUI(QString& command, QString& parameters)
{
	// Every Dither line gets the row, a refused one included, as every one
	// gets the card: the row shows the engine's message instead of leaving
	// the line as raw text.
	if (command == QLatin1String("Dither"))
		return new DitherFilterGUI(parameters);
	return nullptr;
}
