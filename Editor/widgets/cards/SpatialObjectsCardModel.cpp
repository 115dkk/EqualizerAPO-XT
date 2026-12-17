/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "SpatialObjectsCardModel.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
	constexpr auto defaultLayout = L"7.1.4";

	// A failed parse leaves its output untouched. Probe the entire layout
	// (never a prefix of a Speakers list) and the options independently, so
	// one bad field does not hide the others or silently drop a speaker.
	SpatialObjectsCommand readableParts(const QString& parameters)
	{
		const QStringList words = parameters.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
		const QStringList options = {QStringLiteral("LowFrequency"), QStringLiteral("Gain"),
			QStringLiteral("Bed"), QStringLiteral("Objects")};
		qsizetype first = 0;
		while (first < words.size() && !options.contains(words[first], Qt::CaseInsensitive))
			++first;
		// After a named layout even an unknown option belongs to the suffix.
		const bool named = words.value(0).compare(QStringLiteral("Layout"), Qt::CaseInsensitive) == 0;
		const auto prefix = words.mid(0, named ? 2 : first).join(QLatin1Char(' '));
		SpatialObjectsCommand layout;
		std::wstring reason;
		SpatialObjectsCommand::parse(L"SpatialObjects", prefix.toStdWString(), layout, reason);

		// Keep accepted options in the probe so the engine still checks
		// duplicates and the combined gain, even with an unread layout.
		SpatialObjectsCommand result;
		std::wstring accepted = std::wstring(L"Layout ") + defaultLayout;
		while (first < words.size())
		{
			qsizetype next = first + 1;
			while (next < words.size() && !options.contains(words[next], Qt::CaseInsensitive))
				++next;
			const auto probe = accepted + L" " + words.mid(first, next - first).join(QLatin1Char(' ')).toStdWString();
			if (SpatialObjectsCommand::parse(L"SpatialObjects", probe, result, reason))
				accepted = probe;
			first = next;
		}
		result.layoutName = std::move(layout.layoutName);
		result.speakers = std::move(layout.speakers);
		return result;
	}
}

bool SpatialObjectsCardModel::load(const QString& parameters)
{
	std::wstring reason;
	if (!SpatialObjectsCommand::parse(L"SpatialObjects", parameters.toStdWString(), command, reason))
	{
		problem = QString::fromStdWString(reason);
		original = parameters;
		command = readableParts(parameters);
		return false;
	}
	problem.clear();
	original.clear();
	return true;
}

const QString& SpatialObjectsCardModel::error() const
{
	return problem;
}

QStringList SpatialObjectsCardModel::layoutChoices()
{
	QStringList names;
	for (const auto& name : SpatialObjectsCommand::layoutNames())
		names.append(QString::fromStdWString(name));
	return names;
}

bool SpatialObjectsCardModel::hasLayout() const
{
	return !command.speakers.empty();
}

bool SpatialObjectsCardModel::customLayout() const
{
	return hasLayout() && command.layoutName.empty();
}

QString SpatialObjectsCardModel::layoutName() const
{
	return QString::fromStdWString(command.layoutName);
}

void SpatialObjectsCardModel::setLayout(const QString& name)
{
	const auto layout = name.toStdWString();
	if (!SpatialObjectsCommand::namedLayout(layout, command.speakers))
		return;
	command.layoutName = layout;
	finishEdit();
}

QList<SpatialObjectsCardModel::Speaker> SpatialObjectsCardModel::speakers() const
{
	QList<Speaker> result;
	for (const auto& speaker : command.speakers)
		result.append(Speaker{QString::fromStdWString(speaker.name), speaker.azimuthDeg,
			speaker.elevationDeg, speaker.name == L"LFE"});
	return result;
}

double SpatialObjectsCardModel::lowFrequency() const
{
	return command.lowFrequency;
}

void SpatialObjectsCardModel::setLowFrequency(double strength)
{
	if (!std::isfinite(strength))
		return;
	command.lowFrequency = std::clamp(strength, 0.0, 1.0);
	finishEdit();
}

double SpatialObjectsCardModel::gainDb() const
{
	return command.gainDb;
}

double SpatialObjectsCardModel::bedDb() const
{
	return command.bedDb;
}

double SpatialObjectsCardModel::objectsDb() const
{
	return command.objectsDb;
}

void SpatialObjectsCardModel::setGainDb(double db)
{
	setGain(command.gainDb, db);
}

void SpatialObjectsCardModel::setBedDb(double db)
{
	setGain(command.bedDb, db);
}

void SpatialObjectsCardModel::setObjectsDb(double db)
{
	setGain(command.objectsDb, db);
}

void SpatialObjectsCardModel::setGain(double& value, double db)
{
	if (!std::isfinite(db))
		return;
	// Check combined gains through the codec without rebuilding a custom
	// layout's VBAP table for every change.
	const double previous = value;
	value = db;
	SpatialObjectsCommand probe;
	probe.layoutName = defaultLayout;
	probe.gainDb = command.gainDb;
	probe.bedDb = command.bedDb;
	probe.objectsDb = command.objectsDb;
	std::wstring reason;
	if (!SpatialObjectsCommand::parse(L"SpatialObjects", probe.serialize(), probe, reason))
	{
		value = previous;
		return;
	}
	finishEdit();
}

void SpatialObjectsCardModel::finishEdit()
{
	if (!hasLayout())
	{
		command.layoutName = defaultLayout;
		SpatialObjectsCommand::namedLayout(command.layoutName, command.speakers);
	}
	problem.clear();
	original.clear();
}

QString SpatialObjectsCardModel::serialize() const
{
	if (!problem.isEmpty() || !hasLayout())
		return original;
	return QString::fromStdWString(command.serialize());
}
