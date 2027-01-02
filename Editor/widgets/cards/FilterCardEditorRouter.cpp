/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Which card editor a "Filter:" line opens in.
*/

#include <string>

#include "AllPassCardEditor.h"
#include "CardCreators.h"
#include "FilterLineCard.h"
#include "IIRCardEditor.h"
#include "filters/BiQuadCommand.h"
#include "filters/IIRCommand.h"

IFilterGUI* CardEditors::createFilter(FilterTable*, const QString& command, const QString& parameters)
{
	const std::wstring wideCommand = command.toStdWString();
	// The codec's parse rewrites its parameters argument as it consumes tokens, so
	// each parse needs its own copy of the original text.
	std::wstring wideParameters = parameters.toStdWString();
	switch (filterLineCard(command, parameters))
	{
	case FilterLineCard::IirCoefficients:
	{
		IIRCommand cmd;
		if (IIRCommand::parse(wideCommand, wideParameters, cmd))
			return new IIRCardEditor(cmd.order, cmd.coefficients, command);
		break;
	}
	case FilterLineCard::AllPass:
	{
		BiQuadCommand cmd;
		// The command name is carried through verbatim so that editing
		// "Filter 99:" saves "Filter 99:" and not "Filter:".
		if (BiQuadCommand::parse(wideCommand, wideParameters, cmd))
			return new AllPassCardEditor(cmd, command);
		break;
	}
	case FilterLineCard::None:
		break;
	}
	return nullptr;
}
