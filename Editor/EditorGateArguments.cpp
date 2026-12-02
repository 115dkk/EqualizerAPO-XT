/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditorGateArguments.h"

bool EditorGateArguments::isCheckRun(const QStringList& arguments, const QStringList& checkFlags)
{
	for (const QString& argument : arguments)
	{
		for (const QString& flag : checkFlags)
		{
			// A valued option is one check flag whether its value follows or is
			// joined with '=' (audit #566 TD-103).
			if (argument == flag || argument.startsWith(flag + QLatin1Char('=')))
				return true;
		}
	}
	return false;
}
