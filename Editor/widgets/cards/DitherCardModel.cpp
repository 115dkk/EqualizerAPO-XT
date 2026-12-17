/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "DitherCardModel.h"

#include <QCoreApplication>
#include <QStringList>

namespace
{
// The depths the card always offers, in display order. Zero is auto.
const QList<unsigned>& standardDepths()
{
	static const QList<unsigned> depths = { 0u, 16u, 24u };
	return depths;
}

bool parseDither(const QString& parameters, DitherCommand& out)
{
	std::wstring error;
	return DitherCommand::parse(L"Dither", parameters.toStdWString(), out, error);
}
}

QList<DitherAlgorithm> DitherCardModel::algorithmChoices()
{
	return { DitherAlgorithm::Tpdf, DitherAlgorithm::Njad, DitherAlgorithm::Naturalize };
}

namespace
{
	// The engine's reason for a refused line in the interface language: the
	// engine itself only logs English. The English texts are the engine's.
	QString problemText(const DitherCommand& parsed)
	{
		switch (parsed.problem)
		{
		case DitherProblem::MissingAlgorithm:
			return QCoreApplication::translate("DitherCardModel", "Dither needs an algorithm");
		case DitherProblem::TooManyParts:
			return QCoreApplication::translate("DitherCardModel", "Dither accepts an algorithm and one optional depth");
		case DitherProblem::UnknownAlgorithm:
			return QCoreApplication::translate("DitherCardModel", "Unknown Dither algorithm");
		case DitherProblem::DepthOutOfRange:
			//: Shown under a Dither line whose depth is refused. %1 and %2 are
			//: the smallest and the largest depth in bits (8 and 32).
			return QCoreApplication::translate("DitherCardModel", "Dither depth must be auto or an integer from %1 to %2")
				.arg(ditherMinDepth).arg(ditherMaxDepth);
		case DitherProblem::None:
			break;
		}
		return QString::fromStdWString(parsed.error);
	}
}

bool DitherCardModel::load(const QString& parameters)
{
	command = DitherCommand();
	algorithmRead = false;
	depthRead = false;
	problem.clear();
	writtenDepth = 0;

	DitherCommand parsed;
	if (parseDither(parameters, parsed))
	{
		command = parsed;
		algorithmRead = true;
		depthRead = true;
	}
	else
	{
		problem = problemText(parsed);
		// Read what the engine can, a token at a time, through the same
		// codec: the first token alone as an algorithm, the second behind an
		// algorithm the engine knows. Whitespace splits tokens there too.
		const QStringList tokens = parameters.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
		DitherCommand probe;
		if (!tokens.isEmpty() && parseDither(tokens[0], probe))
		{
			command.algorithm = probe.algorithm;
			algorithmRead = true;
		}
		if (tokens.size() < 2)
		{
			depthRead = true;
		}
		else if (parseDither(QStringLiteral("TPDF ") + tokens[1], probe))
		{
			command.depth = probe.depth;
			depthRead = true;
		}
	}

	if (depthRead && !standardDepths().contains(command.depth))
		writtenDepth = command.depth;
	return problem.isEmpty();
}

const QString& DitherCardModel::error() const
{
	return problem;
}

bool DitherCardModel::hasAlgorithm() const
{
	return algorithmRead;
}

DitherAlgorithm DitherCardModel::algorithm() const
{
	return command.algorithm;
}

void DitherCardModel::setAlgorithm(DitherAlgorithm algorithm)
{
	// Only the offered choices can be picked: turning dither off is the
	// line's own switch, not a chip.
	if (!algorithmChoices().contains(algorithm))
		return;
	command.algorithm = algorithm;
	algorithmRead = true;
	if (!depthRead)
	{
		command.depth = 0;
		depthRead = true;
	}
	command.valid = true;
	problem.clear();
}

bool DitherCardModel::hasDepth() const
{
	return depthRead;
}

unsigned DitherCardModel::depth() const
{
	return command.depth;
}

void DitherCardModel::setDepth(unsigned depth)
{
	// Only the offered choices can be picked, and only while the row is live
	// (an algorithm other than Off is selected, so the line written is whole).
	// The written depth stays offered until another one is chosen.
	if (!depthApplies() || !depthChoices().contains(depth))
		return;
	command.depth = depth;
	depthRead = true;
	if (depth != writtenDepth)
		writtenDepth = 0;
	command.valid = true;
	problem.clear();
}

bool DitherCardModel::depthApplies() const
{
	return algorithmRead && command.algorithm != DitherAlgorithm::Off;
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
