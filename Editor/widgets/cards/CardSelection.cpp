/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "CardEditors.h"
#include "FilterLineCard.h"
#include "Editor/widgets/FilterCardModel.h"
#include "filters/ExpressionCommand.h"

#include <QString>

bool CardEditors::acceptsFilterLine(const QString& command, const QString& parameters)
{
	return filterLineCard(command, parameters) != FilterLineCard::None;
}

CardEditors::Creator CardEditors::find(const QString& command, const QString& parameters)
{
	const QString keyword = FilterCardModel::canonicalCommand(command);
	for (const Entry& entry : entries())
	{
		if (keyword != QLatin1String(entry.command))
			continue;
		// A numeric editor would overwrite an unresolved expression on its first edit.
		if (!entry.dynamic && InlineExpression::containsExpression(parameters.toStdWString()))
			return nullptr;
		if (entry.accepts && !entry.accepts(command, parameters))
			return nullptr;
		return entry.create;
	}
	return nullptr;
}
