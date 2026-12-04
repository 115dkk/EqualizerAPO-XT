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

	The depth row offers auto, 16 and 24 bits. A line that names another depth
	(for example 20) keeps it as one extra choice, so the card shows what the
	file says; choosing any other depth drops that extra choice for good.
	While Off is selected the depth is kept, so choosing an algorithm again
	writes the depth the card still shows.
*/

#pragma once

#include <QList>
#include <QString>

#include "filters/DitherCommand.h"

class DitherCardModel
{
public:
	// True when the engine accepts the parameters as a Dither line. The card
	// opens only for such lines; any other line keeps the raw body, which
	// shows it as written.
	static bool accepts(const QString& parameters);

	// Loads a line's parameters. Returns false, and holds Off with auto
	// depth, when the engine refuses them.
	bool load(const QString& parameters);

	DitherAlgorithm algorithm() const;
	void setAlgorithm(DitherAlgorithm algorithm);

	// Zero is auto (the PCM depth the device receives).
	unsigned depth() const;
	void setDepth(unsigned depth);

	// The depth means nothing while Off is selected; the card greys the row.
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
	// A written depth outside the standard choices; zero when there is none.
	unsigned writtenDepth = 0;
};
