/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "filters/SpatialObjectsCommand.h"

class SpatialObjectsCardModel
{
public:
	struct Speaker
	{
		QString name;
		double azimuth = 0.0;     // degrees, clockwise from the front
		double elevation = 0.0;   // degrees, up
		bool lfe = false;
	};

	// Loads a line's parameters. Returns false when the engine refuses them;
	// error() then holds the engine's message, and the parts the engine could
	// not read stay unset.
	bool load(const QString& parameters);
	const QString& error() const;

	// The named layouts in display order.
	static QStringList layoutChoices();
	// Whether a layout is known (a named one or written speakers).
	bool hasLayout() const;
	// True when the line wrote its own speakers. They are kept exactly until
	// a named layout is chosen.
	bool customLayout() const;
	// The named layout; empty for a custom or unread one.
	QString layoutName() const;
	// Chooses a named layout and drops written speakers. Ignored for a name
	// that is not offered.
	void setLayout(const QString& name);
	// The speakers of the current layout, for drawing. Empty when unread.
	QList<Speaker> speakers() const;

	double lowFrequency() const;      // 0 is off
	void setLowFrequency(double strength);   // clamped to 0..1
	double gainDb() const;
	double bedDb() const;
	double objectsDb() const;
	void setGainDb(double db);
	void setBedDb(double db);
	void setObjectsDb(double db);

	// Canonical parameter text through SpatialObjectsCommand::serialize().
	// For a line that could not be read at all, returns the original text
	// until the first setter is called.
	QString serialize() const;

private:
	void finishEdit();
	void setGain(double& value, double db);

	SpatialObjectsCommand command;
	QString problem;
	QString original;
};
