/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The cards of Contour, BassShape, TrebleLift, Harmonics, StereoWidth,
	Compressor and Limiter: their model reads and writes through the engine's codec, so these checks
	pin the written bytes, the knob ranges, what a value beyond a knob keeps,
	and what a line the engine refuses opens as. The commands' row identity
	and picker templates are pinned beside it.
*/

#include <limits>

#include <QString>
#include <QStringList>

#include "Editor/widgets/FilterCardModel.h"
#include "Editor/widgets/FilterCommandCatalog.h"
#include "Editor/widgets/cards/EffectCardModel.h"

#include "EditorLogicTestSupport.h"

namespace
{
using Id = EffectParameterId;

EffectCardModel card(const char* command, const char* parameters)
{
	return EffectCardModel(QLatin1String(command), QLatin1String(parameters));
}

QStringList parameterNames(const EffectCardModel& model)
{
	QStringList names;
	for (const EffectParameter& parameter : model.parameters())
		names.append(QLatin1String(parameter.name));
	return names;
}

EffectParameter parameterOf(const EffectCardModel& model, Id id)
{
	for (const EffectParameter& parameter : model.parameters())
		if (parameter.id == id)
			return parameter;
	fail("the card has the parameter");
	return {};
}
}

TEST_CASE(EditorLogicTests, testEffectCardModelTemplatesAreTheDefaults)
{
	// The picker inserts each command's canonical default line, and an empty
	// line means the same.
	const struct
	{
		const char* command = "";
		const char* effect = "";
		const char* defaults = "";
		QStringList parameters;
	} effects[] = {
		{ "Contour", "contour", "Amount=50% Frequency=3500Hz", { "amount", "frequency" } },
		{ "BassShape", "bassshape", "Mode=Deep Amount=30%", { "amount", "compression" } },
		{ "TrebleLift", "treblelift", "Amount=30% Frequency=8000Hz", { "amount", "frequency" } },
		{ "Harmonics", "harmonics", "Amount=30% Drive=0dB From=3000Hz", { "amount", "drive", "from" } },
		{ "StereoWidth", "stereowidth", "Width=130% Above=0Hz", { "width", "above" } },
	};
	for (const auto& effect : effects)
	{
		const QString command = QLatin1String(effect.command);
		const EffectCardModel empty = card(effect.command, "");
		expectTrue(empty.error().isEmpty(), "an empty line is accepted: " + command);
		expectEqual(empty.serialize(), QLatin1String(effect.defaults), "an empty line is the defaults: " + command);
		expectEqual(empty.command(), command, "the command keeps its spelling: " + command);
		expectEqual(empty.effect(), QLatin1String(effect.effect), "the effect names itself: " + command);
		expectEqual(parameterNames(empty), effect.parameters, "the knobs in order: " + command);
		expectEqual(int(empty.hasMode()), int(command == QLatin1String("BassShape")), "only BassShape has a mode: " + command);

		const QString line = command + QStringLiteral(": ") + QLatin1String(effect.defaults);
		int templates = 0;
		for (const FilterCommandCatalog::TemplateEntry& entry : FilterCommandCatalog::pickerTemplates())
			if (QLatin1String(entry.line) == line)
			{
				templates++;
				expectEqual(FilterCommandCatalog::templatePath(entry), QStringList(QStringLiteral("Effects")),
					"the template stands in Effects: " + command);
			}
		expectEqual(templates, 1, "one picker template inserts the defaults: " + command);

		const FilterCardDescriptor descriptor = FilterCardModel::describeLine(line);
		expectEqual(descriptor.type, QLatin1String(effect.effect), "the row's type is the effect: " + command);
		expectTrue(descriptor.badge.size() <= 4, "the badge has at most four letters: " + command);
	}
}

TEST_CASE(EditorLogicTests, testEffectCardModelEditsOneParameter)
{
	EffectCardModel model = card("Harmonics", "From=2500.5 drive=-3,25db AMOUNT=12.5");
	expectTrue(model.error().isEmpty(), "order, case and comma are the codec's business");
	expectTrue(model.setKnobStep(Id::Amount, 40), "a turn changes the line");
	expectEqual(model.serialize(), QStringLiteral("Amount=40% Drive=-3.25dB From=2500.5Hz"),
		"a knob move leaves the other parameters exactly as written");
	expectFalse(model.setKnobStep(Id::Amount, 40), "the same step again changes nothing");
	expectTrue(model.setValue(Id::Drive, 1.25), "a typed value changes the line");
	expectEqual(model.serialize(), QStringLiteral("Amount=40% Drive=1.25dB From=2500.5Hz"),
		"a typed value is written as typed");
	expectNear(model.defaultValue(Id::From), 3000.0, 0.0, "the double-click value is the codec's default");

	EffectCardModel bass = card("BassShape", "Amount=65.5%");
	expectTrue(bass.mode() == BassShapeCommand::Mode::Deep, "a missing mode is Deep");
	expectFalse(bass.setMode(BassShapeCommand::Mode::Deep), "choosing the current mode changes nothing");
	expectTrue(bass.setMode(BassShapeCommand::Mode::Punch), "choosing the other mode changes the line");
	expectEqual(bass.serialize(), QStringLiteral("Mode=Punch Amount=65.5%"), "and keeps the amount");
	expectEqual(bass.knobStep(Id::Compression), 0, "a line without a compression has none");
	expectTrue(bass.setKnobStep(Id::Compression, 40), "turning it up changes the line");
	expectEqual(bass.serialize(), QStringLiteral("Mode=Punch Amount=65.5% Compression=40%"), "and writes it");
	expectTrue(bass.setValue(Id::Compression, bass.defaultValue(Id::Compression)), "a double-click takes it back");
	expectEqual(bass.serialize(), QStringLiteral("Mode=Punch Amount=65.5%"), "to a line without it");
	bass.setValue(Id::Compression, 150);
	expectNear(bass.value(Id::Compression), 100.0, 0.0, "typed compression stops at 100 percent");
	expectEqual(bass.serialize(), QStringLiteral("Mode=Punch Amount=65.5% Compression=100%"), "the saved amount matches the sound");
	expectTrue(bass.setValue(Id::Amount, 1000), "Punch stays below the dB limit");
	expectFalse(bass.setMode(BassShapeCommand::Mode::Deep), "the same amount would exceed +200 dB in Deep");
	expectFalse(bass.setValue(Id::Amount, 1400), "a typed amount cannot exceed +200 dB in Punch either");
}

TEST_CASE(EditorLogicTests, testEffectCardModelKnobRanges)
{
	EffectCardModel contour = card("Contour", "");
	expectEqual(parameterOf(contour, Id::Amount).knobMaximum, 100, "one step per percent");
	contour.setKnobStep(Id::Frequency, 0);
	expectNear(contour.value(Id::Frequency), 1000.0, 0.0, "Contour's frequency starts at 1 kHz");
	contour.setKnobStep(Id::Frequency, 1000);
	expectNear(contour.value(Id::Frequency), 20000.0, 0.0, "and ends at 20 kHz");
	contour.setKnobStep(Id::Frequency, 500);
	expectNear(contour.value(Id::Frequency), 4472.0, 0.0, "a turn writes the whole Hz the card shows");

	EffectCardModel treble = card("TrebleLift", "");
	treble.setKnobStep(Id::Frequency, 0);
	expectNear(treble.value(Id::Frequency), 2000.0, 0.0, "TrebleLift's frequency starts at 2 kHz");
	treble.setKnobStep(Id::Frequency, 1000);
	expectNear(treble.value(Id::Frequency), 20000.0, 0.0, "and ends at 20 kHz");

	// Drive: 0 dB stands at the centre, where the skins mark a bipolar knob.
	EffectCardModel harmonics = card("Harmonics", "");
	const EffectParameter drive = parameterOf(harmonics, Id::Drive);
	expectTrue(drive.bipolar, "the drive knob is bipolar");
	expectEqual(drive.knobMinimum + drive.knobMaximum, 0, "around step zero");
	expectEqual(harmonics.knobStep(Id::Drive), 0, "0 dB is the centre");
	harmonics.setKnobStep(Id::Drive, drive.knobMinimum);
	expectNear(harmonics.value(Id::Drive), -20.0, 0.0, "the drive goes down to -20 dB");
	harmonics.setKnobStep(Id::Drive, drive.knobMaximum);
	expectNear(harmonics.value(Id::Drive), 6.0, 0.0, "and up to +6 dB");
	harmonics.setKnobStep(Id::Drive, drive.knobMaximum / 2);
	expectNear(harmonics.value(Id::Drive), 3.0, 1e-12, "halfway up is +3 dB");
	harmonics.setKnobStep(Id::Drive, drive.knobMinimum / 2);
	expectNear(harmonics.value(Id::Drive), -10.0, 1e-12, "halfway down is -10 dB");

	// The bottom step of From and Above is 0 Hz, the whole signal; the next
	// one is where the sweep starts.
	const EffectParameter from = parameterOf(harmonics, Id::From);
	harmonics.setKnobStep(Id::From, from.knobMinimum);
	expectNear(harmonics.value(Id::From), 0.0, 0.0, "From's bottom step is 0 Hz");
	harmonics.setKnobStep(Id::From, from.knobMinimum + 1);
	expectNear(harmonics.value(Id::From), 500.0, 0.0, "and the next one 500 Hz");
	harmonics.setKnobStep(Id::From, from.knobMaximum);
	expectNear(harmonics.value(Id::From), 20000.0, 0.0, "up to 20 kHz");

	EffectCardModel width = card("StereoWidth", "Width=100% Above=0");
	const EffectParameter percent = parameterOf(width, Id::Width);
	expectTrue(percent.bipolar, "the width knob is bipolar");
	expectEqual(width.knobStep(Id::Width) * 2, percent.knobMinimum + percent.knobMaximum, "100% is the centre");
	expectEqual(percent.knobMaximum, 200, "up to 200%");
	const EffectParameter above = parameterOf(width, Id::Above);
	expectEqual(width.knobStep(Id::Above), above.knobMinimum, "0 Hz is Above's bottom step");
	width.setKnobStep(Id::Above, above.knobMinimum + 1);
	expectNear(width.value(Id::Above), 20.0, 0.0, "the next one is 20 Hz");
	width.setKnobStep(Id::Above, above.knobMaximum);
	expectNear(width.value(Id::Above), 2000.0, 0.0, "up to 2 kHz");
}

TEST_CASE(EditorLogicTests, testEffectCardModelKeepsValuesBeyondTheKnob)
{
	EffectCardModel model = card("Harmonics", "Amount=250% Drive=-40dB From=12.5Hz");
	expectEqual(model.knobStep(Id::Amount), 100, "a large amount pegs at the top");
	expectEqual(model.knobStep(Id::Drive), parameterOf(model, Id::Drive).knobMinimum, "a low drive pegs at the bottom");
	expectEqual(model.knobStep(Id::From), 1, "a frequency below the sweep is not shown as 0 Hz");
	expectNear(model.value(Id::Amount), 250.0, 0.0, "the card shows the written amount");
	expectEqual(model.serialize(), QStringLiteral("Amount=250% Drive=-40dB From=12.5Hz"), "and writes it back");

	// Typed values are clamped only at what the engine refuses.
	EffectCardModel contour = card("Contour", "");
	expectTrue(contour.setValue(Id::Amount, 400.0), "a typed amount beyond the knob is taken");
	expectNear(contour.value(Id::Amount), 400.0, 0.0, "as typed");
	contour.setValue(Id::Amount, -5.0);
	expectNear(contour.value(Id::Amount), 0.0, 0.0, "a negative amount becomes 0");
	contour.setValue(Id::Frequency, 40.0);
	expectNear(contour.value(Id::Frequency), 40.0, 0.0, "a frequency below the knob is taken");
	contour.setValue(Id::Frequency, 0.0);
	expectTrue(contour.value(Id::Frequency) > 0.0, "a frequency the engine refuses at 0 stays positive");
	const QString before = contour.serialize();
	expectFalse(contour.setValue(Id::Amount, std::numeric_limits<double>::infinity()), "an infinite value is no edit");
	expectFalse(contour.setValue(Id::Amount, std::numeric_limits<double>::quiet_NaN()), "nor is one that is no number");
	expectEqual(contour.serialize(), before, "and the line stays");
	expectTrue(card("Contour", qPrintable(before)).error().isEmpty(), "every line the card writes is accepted");
}

TEST_CASE(EditorLogicTests, testEffectCardModelShowsTheFractionTheLineSpells)
{
	EffectCardModel model = card("Harmonics", "Amount=33.5% Drive=-7.25dB From=0.4Hz");
	expectEqual(model.displayDecimals(Id::Amount), 1, "33.5 % is not shown as a whole number");
	expectEqual(model.displayDecimals(Id::Drive), 2, "-7.25 dB keeps its second decimal");
	expectEqual(model.displayDecimals(Id::From), 1, "0.4 Hz is not shown as the 0 Hz that means the whole signal");
	model.setKnobStep(Id::Amount, 40);
	expectEqual(model.displayDecimals(Id::Amount), 0, "a turned knob shows whole percents again");
	expectEqual(card("Harmonics", "Amount=33.33333%").displayDecimals(Id::Amount), 2, "two decimals are the most");
	expectEqual(card("Harmonics", "Drive=3dB").displayDecimals(Id::Drive), 1, "the parameter's own decimals are the least");
}

TEST_CASE(EditorLogicTests, testEffectCardModelRefusedLine)
{
	EffectCardModel model = card("TrebleLift", "Amount=90% Frequency=0Hz");
	expectEqual(model.error(), QStringLiteral("Frequency must be positive"), "the engine's message is kept");
	expectNear(model.value(Id::Amount), 30.0, 0.0, "a refused line opens on the defaults");
	// The first edit writes a canonical line, one that lands on the default
	// included.
	expectTrue(model.setValue(Id::Amount, 30.0), "an edit of a refused line is always written");
	expectTrue(model.error().isEmpty(), "and clears the message");
	expectEqual(model.serialize(), QStringLiteral("Amount=30% Frequency=8000Hz"), "with a canonical line");
	expectFalse(model.setValue(Id::Amount, 30.0), "the same value again changes nothing");

	EffectCardModel bass = card("BassShape", "Mode=Loud");
	expectFalse(bass.error().isEmpty(), "an unknown mode is refused");
	expectTrue(bass.setMode(BassShapeCommand::Mode::Deep), "choosing the shown mode writes the line");
	expectEqual(bass.serialize(), QStringLiteral("Mode=Deep Amount=30%"), "with the defaults");
}

TEST_CASE(EditorLogicTests, testEffectCardModelDynamics)
{
	const struct
	{
		const char* command = "";
		const char* effect = "";
		const char* defaults = "";
		QStringList parameters;
	} commands[] = {
		{ "Compressor", "compressor", "Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms", { "threshold", "ratio", "attack", "release" } },
		{ "Limiter", "limiter", "Ceiling -3 dB Release 70 ms", { "ceiling", "release" } },
	};
	for (const auto& entry : commands)
	{
		const QString command = QLatin1String(entry.command);
		const EffectCardModel model = card(entry.command, entry.defaults);
		expectTrue(model.error().isEmpty(), "the template is accepted: " + command);
		expectEqual(model.serialize(), QLatin1String(entry.defaults), "and written back as it is: " + command);
		expectEqual(model.command(), command, "the command keeps its spelling: " + command);
		expectEqual(model.effect(), QLatin1String(entry.effect), "the card names itself: " + command);
		expectEqual(parameterNames(model), entry.parameters, "the knobs in order: " + command);
		expectFalse(model.hasMode(), "no mode: " + command);
		const QString line = command + QStringLiteral(": ") + QLatin1String(entry.defaults);
		int templates = 0;
		for (const FilterCommandCatalog::TemplateEntry& candidate : FilterCommandCatalog::pickerTemplates())
			if (QLatin1String(candidate.line) == line)
			{
				templates++;
				expectEqual(FilterCommandCatalog::templatePath(candidate), QStringList(QStringLiteral("Effects")),
					"the template stands in Effects: " + command);
			}
		expectEqual(templates, 1, "one picker template: " + command);
		expectEqual(FilterCardModel::describeLine(line).type, QLatin1String(entry.effect), "the row's type: " + command);

		// Without a level the engine refuses the line; the card opens on the
		// values the picker inserts.
		const EffectCardModel empty = card(entry.command, "");
		expectFalse(empty.error().isEmpty(), "a line without a level is refused: " + command);
		expectEqual(empty.serialize(), QLatin1String(entry.defaults), "and opens on the defaults: " + command);
	}

	EffectCardModel model = card("Compressor", "Threshold -16 dB");
	const EffectParameter threshold = parameterOf(model, Id::Threshold);
	model.setKnobStep(Id::Threshold, threshold.knobMinimum);
	expectNear(model.value(Id::Threshold), -60.0, 0.0, "the threshold goes down to -60 dB");
	model.setKnobStep(Id::Threshold, threshold.knobMinimum + 1);
	expectNear(model.value(Id::Threshold), -59.5, 0.0, "in half decibels");
	model.setKnobStep(Id::Threshold, threshold.knobMaximum);
	expectNear(model.value(Id::Threshold), 0.0, 0.0, "and up to 0 dB");
	model.setKnobStep(Id::Ratio, 0);
	expectNear(model.value(Id::Ratio), 1.0, 0.0, "the ratio starts at 1");
	model.setKnobStep(Id::Ratio, 1000);
	expectNear(model.value(Id::Ratio), 20.0, 0.0, "and ends at 20");
	const EffectParameter attack = parameterOf(model, Id::Attack);
	model.setKnobStep(Id::Attack, attack.knobMinimum);
	expectNear(model.value(Id::Attack), 0.0, 0.0, "the bottom step of the attack is 0 ms");
	model.setKnobStep(Id::Attack, attack.knobMinimum + 1);
	expectNear(model.value(Id::Attack), 0.1, 1e-12, "the next one 0.1 ms");
	model.setKnobStep(Id::Attack, attack.knobMaximum);
	expectNear(model.value(Id::Attack), 200.0, 0.0, "up to 200 ms");
	const EffectParameter release = parameterOf(model, Id::Release);
	model.setKnobStep(Id::Release, release.knobMinimum + 1);
	expectNear(model.value(Id::Release), 5.0, 0.0, "the release starts at 5 ms above 0");
	model.setKnobStep(Id::Release, release.knobMaximum);
	expectNear(model.value(Id::Release), 2000.0, 0.0, "up to 2000 ms");

	// Values beyond the knobs peg them and stay as written.
	EffectCardModel loud = card("Limiter", "Ceiling 2,5 dB Release 0,25 ms");
	const EffectParameter ceiling = parameterOf(loud, Id::Ceiling);
	expectEqual(loud.knobStep(Id::Ceiling), ceiling.knobMaximum, "a ceiling above 0 dB pegs at the top");
	expectEqual(loud.knobStep(Id::Release), 1, "a short release is not shown as 0 ms");
	expectEqual(loud.displayDecimals(Id::Release), 2, "0.25 ms keeps its decimals");
	expectEqual(loud.serialize(), QStringLiteral("Ceiling 2.5 dB Release 0.25 ms"), "and the line keeps both");
	loud.setKnobStep(Id::Ceiling, ceiling.knobMaximum - 3);
	expectEqual(loud.serialize(), QStringLiteral("Ceiling -0.3 dB Release 0.25 ms"), "the ceiling turns in tenths");
	expectNear(loud.defaultValue(Id::Ceiling), -3.0, 0.0, "the limiter has defaults of its own");
	expectNear(loud.defaultValue(Id::Release), 70.0, 0.0, "for both knobs");

	// Typed values stop at what the engine refuses, so every line the card
	// writes is accepted.
	model.setValue(Id::Ratio, 0.2);
	expectNear(model.value(Id::Ratio), 1.0, 0.0, "a ratio below 1 becomes 1");
	model.setValue(Id::Attack, -4.0);
	expectNear(model.value(Id::Attack), 0.0, 0.0, "a negative time becomes 0");
	for (const double level : { -1e9, 1e9, 3.0 })
	{
		model.setValue(Id::Threshold, level);
		expectTrue(card("Compressor", qPrintable(model.serialize())).error().isEmpty(), "every line the card writes is accepted");
	}
	expectNear(model.value(Id::Threshold), 3.0, 0.0, "a threshold above 0 dB is taken as typed");
}
