/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/LinkwitzTransformCommand.h"
#include "LinkwitzTransformFilterGUI.h"
#include "LinkwitzTransformFilterGUIFactory.h"
#include "../FilterGUIFactoryRegistry.h"

REGISTER_FILTER_GUI_FACTORY(FilterGUIFactoryOrder::LinkwitzTransform, LinkwitzTransformFilterGUIFactory)

LinkwitzTransformFilterGUIFactory::LinkwitzTransformFilterGUIFactory() = default;

LinkwitzTransformFilterGUIFactory::~LinkwitzTransformFilterGUIFactory() = default;

IFilterGUI* LinkwitzTransformFilterGUIFactory::createFilterGUI(QString& command, QString& parameters)
{
	// Parse through the shared codec so the GUI accepts exactly what the
	// engine accepts.
	LinkwitzTransformCommand cmd;
	if (!LinkwitzTransformCommand::parse(command.toStdWString(), parameters.toStdWString(), cmd))
		return nullptr;
	return new LinkwitzTransformFilterGUI(cmd.f0, cmd.q0, cmd.fp, cmd.qp);
}
