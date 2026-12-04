/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "DitherCardModel.h"

namespace
{
// The depths the card always offers, in display order. Zero is auto.
const QList<unsigned>& standardDepths()
{
	static const QList<unsigned> depths = { 0u, 16u, 24u };
	return depths;
}
}

bool DitherCardModel::accepts(const QString& parameters)
{
	DitherCommand parsed;
	return DitherCommand::parse(L"Dither", parameters.toStdWString(), parsed) && parsed.valid;
}

bool DitherCardModel::load(const QString& parameters)
{
	DitherCommand parsed;
	DitherCommand::parse(L"Dither", parameters.toStdWString(), parsed);
	if (!parsed.valid)
	{
		command = DitherCommand();
		writtenDepth = 0;
		return false;
	}

	command = parsed;
	writtenDepth = standardDepths().contains(command.depth) ? 0u : command.depth;
	return true;
}

DitherAlgorithm DitherCardModel::algorithm() const
{
	return command.algorithm;
}

void DitherCardModel::setAlgorithm(DitherAlgorithm algorithm)
{
	command.algorithm = algorithm;
	command.valid = true;
}

unsigned DitherCardModel::depth() const
{
	return command.depth;
}

void DitherCardModel::setDepth(unsigned depth)
{
	// Only the offered choices can be picked; the written depth stays
	// offered until another one is chosen.
	if (!depthChoices().contains(depth))
		return;
	command.depth = depth;
	if (depth != writtenDepth)
		writtenDepth = 0;
}

bool DitherCardModel::depthApplies() const
{
	return command.algorithm != DitherAlgorithm::Off;
}

QList<unsigned> DitherCardModel::depthChoices() const
{
	QList<unsigned> choices = standardDepths();
	if (writtenDepth != 0)
		choices.append(writtenDepth);
	return choices;
}

unsigned DitherCardModel::extraDepth() const
{
	return writtenDepth;
}

QString DitherCardModel::serialize() const
{
	return QString::fromStdWString(command.serialize());
}
