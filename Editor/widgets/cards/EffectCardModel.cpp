/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EffectCardModel.h"
#include "LogKnobScale.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <type_traits>

namespace
{
using Id = EffectParameterId;

// The drive knob turns from -20 to +6 dB with 0 dB at its centre, where every
// skin marks a bipolar knob's neutral, so a step is 0.1 dB below the centre
// and 0.03 dB above it.
constexpr int DriveSteps = 200;
constexpr double DriveFloorDb = 20.0;
constexpr double DriveCeilingDb = 6.0;

// A frequency the engine refuses at zero is clamped here instead.
constexpr double LowestFrequency = 1.0;

struct CommandName
{
	const char* command;
	const char* effect;
};

CommandName nameOf(const ContourCommand&) { return {"Contour", "contour"}; }
CommandName nameOf(const BassShapeCommand&) { return {"BassShape", "bassshape"}; }
CommandName nameOf(const TrebleLiftCommand&) { return {"TrebleLift", "treblelift"}; }
CommandName nameOf(const HarmonicsCommand&) { return {"Harmonics", "harmonics"}; }
CommandName nameOf(const StereoWidthCommand&) { return {"StereoWidth", "stereowidth"}; }

// A parameter's knob: what the card shows, and the scale of a frequency.
struct Dial
{
	EffectParameter shown{};
	LogKnobScale scale{};
};

constexpr int LogSteps = LogKnobScale::Steps;
constexpr Dial Amount{{Id::Amount, "amount", "%", 0, 0, 100, false}};
constexpr Dial ContourFrequency{{Id::Frequency, "frequency", "Hz", 0, 0, LogSteps, false}, {1000.0, 20000.0}};
constexpr Dial TrebleFrequency{{Id::Frequency, "frequency", "Hz", 0, 0, LogSteps, false}, {2000.0, 20000.0}};
constexpr Dial Drive{{Id::Drive, "drive", "dB", 1, -DriveSteps, DriveSteps, true}};
// From and Above have one step more than the scale: the bottom step is 0 Hz.
constexpr Dial From{{Id::From, "from", "Hz", 0, 0, LogSteps + 1, false}, {500.0, 20000.0}};
constexpr Dial Width{{Id::Width, "width", "%", 0, 0, 200, true}};
constexpr Dial Above{{Id::Above, "above", "Hz", 0, 0, LogSteps + 1, false}, {20.0, 2000.0}};

QList<Dial> dialsOf(const ContourCommand&) { return {Amount, ContourFrequency}; }
QList<Dial> dialsOf(const BassShapeCommand&) { return {Amount}; }
QList<Dial> dialsOf(const TrebleLiftCommand&) { return {Amount, TrebleFrequency}; }
QList<Dial> dialsOf(const HarmonicsCommand&) { return {Amount, Drive, From}; }
QList<Dial> dialsOf(const StereoWidthCommand&) { return {Width, Above}; }

template<class Command>
Dial dialOf(const Command& command, Id id)
{
	const QList<Dial> dials = dialsOf(command);
	return *std::find_if(dials.begin(), dials.end(), [id](const Dial& dial) { return dial.shown.id == id; });
}

// Where a command keeps a parameter. An id the command does not have never
// arrives: callers take ids from parameters().
auto fieldOf(const ContourCommand&, Id id)
{
	return id == Id::Amount ? &ContourCommand::amountPercent : &ContourCommand::frequencyHz;
}
auto fieldOf(const BassShapeCommand&, Id)
{
	return &BassShapeCommand::amountPercent;
}
auto fieldOf(const TrebleLiftCommand&, Id id)
{
	return id == Id::Amount ? &TrebleLiftCommand::amountPercent : &TrebleLiftCommand::frequencyHz;
}
auto fieldOf(const HarmonicsCommand&, Id id)
{
	return id == Id::Amount ? &HarmonicsCommand::amountPercent
		: id == Id::Drive ? &HarmonicsCommand::driveDb : &HarmonicsCommand::fromHz;
}
auto fieldOf(const StereoWidthCommand&, Id id)
{
	return id == Id::Width ? &StereoWidthCommand::widthPercent : &StereoWidthCommand::aboveHz;
}

int stepFromValue(const Dial& dial, double value)
{
	switch (dial.shown.id)
	{
	case Id::Amount:
	case Id::Width:
		return static_cast<int>(std::lround(std::clamp(value, 0.0, double(dial.shown.knobMaximum))));
	case Id::Drive:
		return static_cast<int>(std::lround(value < 0.0
			? std::max(value / DriveFloorDb, -1.0) * DriveSteps
			: std::min(value / DriveCeilingDb, 1.0) * DriveSteps));
	case Id::From:
	case Id::Above:
		// Only 0 Hz stands at the bottom step, because it means the whole
		// signal; a frequency below the sweep stands one step above it.
		return value <= 0.0 ? 0 : 1 + dial.scale.stepOf(value);
	case Id::Frequency:
		break;
	}
	return dial.scale.stepOf(value);
}

double valueFromStep(const Dial& dial, int step)
{
	switch (dial.shown.id)
	{
	case Id::Amount:
	case Id::Width:
		return step;
	case Id::Drive:
		return step * (step < 0 ? DriveFloorDb : DriveCeilingDb) / DriveSteps;
	case Id::From:
	case Id::Above:
		return step <= 0 ? 0.0 : dial.scale.valueAt(step - 1);
	case Id::Frequency:
		break;
	}
	return dial.scale.valueAt(step);
}
}

EffectCardModel::EffectCardModel(const QString& command, const QString& parameters)
{
	const std::wstring word = command.toStdWString();
	const std::wstring text = parameters.toStdWString();
	std::wstring error;
	// parse() answers a foreign command with an empty message and leaves the
	// defaults in place for a line it refuses, so the one command that is
	// named here is found whether or not its line can be read.
	const auto claims = [&](auto candidate) {
		if (command != QLatin1String(nameOf(candidate).command))
			return false;
		decltype(candidate)::parse(word, text, candidate, &error);
		current = candidate;
		problem = QString::fromStdWString(error);
		return true;
	};
	(void)(claims(ContourCommand()) || claims(BassShapeCommand()) || claims(TrebleLiftCommand())
		|| claims(HarmonicsCommand()) || claims(StereoWidthCommand()));
}

QString EffectCardModel::command() const
{
	return std::visit([](const auto& command) { return QString::fromLatin1(nameOf(command).command); }, current);
}

QString EffectCardModel::effect() const
{
	return std::visit([](const auto& command) { return QString::fromLatin1(nameOf(command).effect); }, current);
}

const QString& EffectCardModel::error() const
{
	return problem;
}

QList<EffectParameter> EffectCardModel::parameters() const
{
	QList<EffectParameter> shown;
	for (const Dial& dial : std::visit([](const auto& command) { return dialsOf(command); }, current))
		shown.append(dial.shown);
	return shown;
}

double EffectCardModel::value(EffectParameterId id) const
{
	return std::visit([id](const auto& command) { return command.*fieldOf(command, id); }, current);
}

double EffectCardModel::defaultValue(EffectParameterId id) const
{
	return std::visit([id](const auto& command) {
		const std::decay_t<decltype(command)> defaults;
		return defaults.*fieldOf(defaults, id);
	}, current);
}

int EffectCardModel::knobStep(EffectParameterId id) const
{
	return std::visit([id](const auto& command) {
		return stepFromValue(dialOf(command, id), command.*fieldOf(command, id));
	}, current);
}

int EffectCardModel::displayDecimals(EffectParameterId id) const
{
	constexpr int most = 2;
	int decimals = 0;
	for (const EffectParameter& parameter : parameters())
		if (parameter.id == id)
			decimals = parameter.decimals;
	double scaled = value(id) * std::pow(10.0, decimals);
	for (; decimals < most && std::abs(scaled - std::round(scaled)) > 1e-6; ++decimals)
		scaled *= 10.0;
	return decimals;
}

bool EffectCardModel::setValue(EffectParameterId id, double value)
{
	if (!std::isfinite(value))
		return false;
	if (id == Id::Frequency && value <= 0.0)
		value = LowestFrequency;
	else if (id != Id::Drive && value <= 0.0)
		value = 0.0;
	return std::visit([this, id, value](auto& command) {
		double& target = command.*fieldOf(command, id);
		const bool changed = target != value;
		target = value;
		return edited(changed);
	}, current);
}

bool EffectCardModel::setKnobStep(EffectParameterId id, int step)
{
	const Dial dial = std::visit([id](const auto& command) { return dialOf(command, id); }, current);
	const double shownPart = std::pow(10.0, dial.shown.decimals);
	return setValue(id, std::round(valueFromStep(dial, step) * shownPart) / shownPart);
}

bool EffectCardModel::hasMode() const
{
	return std::holds_alternative<BassShapeCommand>(current);
}

BassShapeCommand::Mode EffectCardModel::mode() const
{
	const BassShapeCommand* bass = std::get_if<BassShapeCommand>(&current);
	return bass != nullptr ? bass->mode : BassShapeCommand::Mode::Deep;
}

bool EffectCardModel::setMode(BassShapeCommand::Mode mode)
{
	BassShapeCommand* bass = std::get_if<BassShapeCommand>(&current);
	if (bass == nullptr)
		return false;
	const bool changed = bass->mode != mode;
	bass->mode = mode;
	return edited(changed);
}

QString EffectCardModel::serialize() const
{
	return std::visit([](const auto& command) { return QString::fromStdWString(command.serialize()); }, current);
}

// A refused line is replaced by any edit, one that lands on the default the
// card already shows included.
bool EffectCardModel::edited(bool valueChanged)
{
	const bool wasRefused = !problem.isEmpty();
	problem.clear();
	return valueChanged || wasRefused;
}
