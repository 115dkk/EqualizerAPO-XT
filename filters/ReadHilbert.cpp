/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "filters/ConfigReaders.h"
#include "HilbertCommand.h"
#include "HilbertFilter.h"

LineOutcome config::readHilbert(ConfigLine& line)
{
	HilbertCommand parsed;
	std::wstring error;
	if (!HilbertCommand::parse(line.command, line.parameters, parsed, &error))
	{
		if (error.empty())
			return LineOutcome::notMine();
		return LineOutcome::malformed(error);
	}
	return LineOutcome::produced(singleFilter(makeFilter<HilbertFilter>(parsed)));
}
