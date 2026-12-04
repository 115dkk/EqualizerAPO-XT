/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	DitherCardModel is the state behind the Dither card's two chip rows, kept
	Qt-widget-free so EditorLogicTests can pin the written bytes. It reads and
	writes through the engine's own codec (filters/DitherCommand), so the card
	accepts exactly what the engine accepts and writes the engine's canonical
	text ("TPDF 24", "NJAD auto", "Naturalize 16", "Off").

	The algorithm row offers TPDF, NJAD and Naturalize. Switching the line off
	is how a user turns dither off, so the card has no Off choice; a line that
	says "Off" (written outside the Editor) loads with no algorithm choice
	selected, its depth kept and greyed, and choosing an algorithm writes that
	algorithm with the depth the card shows.

	The depth row offers auto, 16 and 24 bits. A line that names another depth
	(for example 20) keeps it as one extra choice, so the card shows what the
	file says; choosing any other depth drops that extra choice for good.

	A line the engine refuses ("Foo", "TPDF 40") still opens the card: the
	model keeps the engine's message and the parts the engine can read, and
	leaves the others unset, so no chip claims what the line does not say.
	The first edit writes a canonical line and clears the message.
*/

#pragma once

#include <QList>
#include <QString>

#include "filters/DitherCommand.h"

class DitherCardModel
{
public:
	// Loads a line's parameters. Returns false when the engine refuses them;
	// error() then holds the engine's message.
	bool load(const QString& parameters);

	// The engine's message for a refused line; empty once the line is valid.
	const QString& error() const;

	// The algorithm chips in display order: TPDF, NJAD, Naturalize. Off is
	// not one of them.
	static QList<DitherAlgorithm> algorithmChoices();

	// Whether the line names an algorithm the engine knows. A refused line
	// can lack one; no algorithm chip is checked then, and none is for Off.
	bool hasAlgorithm() const;
	DitherAlgorithm algorithm() const;
	// Ignored for an algorithm no chip offers (Off). Also settles an unread
	// depth as auto, so the line it writes is whole.
	void setAlgorithm(DitherAlgorithm algorithm);

	// Whether the depth is known: a line without a depth token reads as
	// auto, as the engine reads it; a depth token the engine refuses leaves
	// the depth unread and no depth chip checked.
	bool hasDepth() const;
	// Zero is auto (the PCM depth the device receives).
	unsigned depth() const;
	// Ignored while the depth row is greyed, or for a depth no chip offers.
	void setDepth(unsigned depth);

	// The depth means something only once an algorithm other than Off is
	// selected; the card greys the row otherwise.
	bool depthApplies() const;

	// The depth chips in display order: auto (0), 16, 24, then the depth the
	// line wrote when it is none of those, until another depth is chosen.
	QList<unsigned> depthChoices() const;
	// That written depth while it is still offered; zero when there is none.
	unsigned extraDepth() const;

	// Canonical parameter text through DitherCommand::serialize().
	QString serialize() const;

private:
	DitherCommand command;
	bool algorithmRead = false;
	bool depthRead = false;
	QString problem;
	// A written depth outside the standard choices; zero when there is none.
	unsigned writtenDepth = 0;
};
