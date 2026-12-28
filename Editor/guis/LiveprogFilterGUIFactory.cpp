/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/liveprog/LiveprogCommand.h"
#include "LiveprogFilterGUI.h"
#include "LiveprogFilterGUIFactory.h"
#include "../FilterGUIFactoryRegistry.h"
#include "../FilterTable.h"

REGISTER_FILTER_GUI_FACTORY(FilterGUIFactoryOrder::Liveprog, LiveprogFilterGUIFactory)

IFilterGUI* LiveprogFilterGUIFactory::createFilterGUI(QString& command, QString& parameters)
{
	// Parse through the shared codec so the GUI accepts exactly what the
	// engine accepts.
	LiveprogCommand cmd;
	if (!LiveprogCommand::parse(command.toStdWString(), parameters.toStdWString(), cmd))
		return nullptr;

	return new LiveprogFilterGUI(filterTable->getConfigPath(),
		QString::fromStdWString(cmd.scriptPath), cmd.parameterValues);
}
