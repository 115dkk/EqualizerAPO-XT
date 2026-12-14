/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <limits>
#include <locale>
#include <utility>

#include <QLocale>
#include <QScopeGuard>

#include "Editor/widgets/cards/SpatialObjectsCardModel.h"
#include "EditorLogicTestSupport.h"

TEST_CASE(EditorLogicTests, testSpatialObjectsCardModelNamedLayouts)
{
	const QStringList names = {"5.1", "7.1", "5.1.4", "7.1.4", "9.1.6"};
	expectEqual(SpatialObjectsCardModel::layoutChoices(), names, "layout choices in display order");
	SpatialObjectsCardModel model;
	for (const auto& name : names)
	{
		const QString text = QStringLiteral("Layout ") + name;
		requireTrue(model.load(text), "loads " + text);
		expectTrue(model.hasLayout() && !model.customLayout(), "the named layout is selected");
		expectEqual(model.layoutName(), name, "named layout spelling");
		expectEqual(model.serialize(), text, "defaults need no options");
		model.setLayout(name);
		expectEqual(model.serialize(), text, "choosing the layout writes the same line");
	}
	const SpatialObjectsCardModel::Speaker expected[] = {
		{"L", -30}, {"R", 30}, {"C"}, {"LFE", 0, 0, true},
		{"RL", -150}, {"RR", 150}, {"SL", -90}, {"SR", 90},
		{"TFL", -45, 45}, {"TFR", 45, 45}, {"TRL", -135, 45}, {"TRR", 135, 45}
	};
	model.setLayout("7.1.4");
	const auto speakers = model.speakers();
	requireEqual(int(speakers.size()), 12, "7.1.4 speaker count");
	for (int i = 0; i < 12; ++i)
	{
		expectEqual(speakers[i].name, expected[i].name, "speaker order");
		expectTrue(speakers[i].lfe == expected[i].lfe, "only LFE is marked");
		expectTrue(speakers[i].azimuth == expected[i].azimuth && speakers[i].elevation == expected[i].elevation,
			"angles for " + expected[i].name);
	}
}

TEST_CASE(EditorLogicTests, testSpatialObjectsCardModelOptions)
{
	SpatialObjectsCardModel model;
	requireTrue(model.load("  lAyOuT\t 5.1.4  oBJeCts 0db  BED -0 dB GAIN 0DB lowFREQUENCY 0.00  "),
		"case, spacing and explicit defaults");
	expectEqual(model.serialize(), "Layout 5.1.4", "explicit defaults are omitted");
	model.setObjectsDb(2.25);
	expectEqual(model.serialize(), "Layout 5.1.4 Objects 2.25 dB", "only the changed option");
	model.setBedDb(-1.5);
	model.setGainDb(-3);
	model.setLowFrequency(0.5);
	const QString canonical = "Layout 5.1.4 LowFrequency 0.5 Gain -3 dB Bed -1.5 dB Objects 2.25 dB";
	expectEqual(model.serialize(), canonical, "canonical order and units");
	SpatialObjectsCardModel again;
	requireTrue(again.load(model.serialize()), "the engine accepts the written options");
	expectTrue(again.lowFrequency() == 0.5 && again.gainDb() == -3 && again.bedDb() == -1.5
		&& again.objectsDb() == 2.25, "all options round trip");
	again.setBedDb(0);
	again.setLowFrequency(-1);
	expectEqual(again.serialize(), "Layout 5.1.4 Gain -3 dB Objects 2.25 dB", "zero and clamped zero disappear");
	again.setLowFrequency(1.25);
	expectTrue(again.lowFrequency() == 1.0, "strength stops at one");
	again.setLayout("stereo");
	again.setGainDb(std::numeric_limits<double>::infinity());
	again.setLowFrequency(std::numeric_limits<double>::quiet_NaN());
	again.setObjectsDb(20000);
	expectEqual(again.serialize(), "Layout 5.1.4 LowFrequency 1 Gain -3 dB Objects 2.25 dB",
		"unavailable choices and invalid numbers leave a valid line intact");
}

TEST_CASE(EditorLogicTests, testSpatialObjectsCardModelCustomSpeakers)
{
	SpatialObjectsCardModel model;
	requireTrue(model.load(" sPeaKeRs  left -30.123456789012344 1.25 r 30.500 0 C 0 0 lfe 9 4 SL -110 0 SR 110 0"),
		"a written speaker list loads");
	expectTrue(model.hasLayout() && model.customLayout() && model.layoutName().isEmpty(), "no named choice");
	const auto before = model.speakers();
	requireEqual(int(before.size()), 6, "written speaker count");
	expectTrue(before[3].lfe && before[3].azimuth == 0 && before[3].elevation == 0, "LFE has no direction");
	model.setLayout("unknown");
	model.setGainDb(-6.020599913279624);
	const QString text = "Speakers LEFT -30.123456789012344 1.25 R 30.5 0 C 0 0 LFE 0 0 SL -110 0 SR 110 0 Gain -6.020599913279624 dB";
	expectEqual(model.serialize(), text, "option edits keep the written speakers and precision");
	requireTrue(model.load(model.serialize()), "the written speaker list reloads");
	const auto after = model.speakers();
	requireEqual(int(after.size()), int(before.size()), "all speakers survive");
	for (qsizetype i = 0; i < before.size(); ++i)
	{
		expectEqual(after[i].name, before[i].name, "speaker names and order survive");
		expectTrue(after[i].lfe == before[i].lfe && after[i].azimuth == before[i].azimuth
			&& after[i].elevation == before[i].elevation, "speaker angles and LFE survive exactly");
	}
	expectTrue(model.gainDb() == -6.020599913279624, "gain survives exactly");
	model.setLayout("7.1");
	expectFalse(model.customLayout(), "a named choice replaces the written list");
	expectEqual(int(model.speakers().size()), 8, "the new speaker list replaces the old one");
	expectEqual(model.serialize(), "Layout 7.1 Gain -6.020599913279624 dB", "the gain stays");
}

TEST_CASE(EditorLogicTests, testSpatialObjectsCardModelRefusedLines)
{
	SpatialObjectsCardModel model;
	const std::pair<QString, QString> cases[] = {
		{"", ""}, {"  Layout  mystery  ", ""}, {"Speakers L -30 0 R 30 0 C 0 0 LFE 0 0 SL bad 0", ""},
		{"Layout 5.1  LowFrequency 1.1", "5.1"}, {"Layout 7.1 Gain 20000 dB", "7.1"},
		{"  Layout 9.1.6 unexpected", "9.1.6"}
	};
	for (const auto& [text, layout] : cases)
	{
		SpatialObjectsCommand command;
		std::wstring reason;
		requireTrue(!SpatialObjectsCommand::parse(L"SpatialObjects", text.toStdWString(), command, &reason), "engine refusal");
		expectFalse(model.load(text), "card refuses " + text);
		expectEqual(model.error(), QString::fromStdWString(reason), "the engine's exact reason");
		expectFalse(model.error().isEmpty(), "there is a reason");
		expectEqual(model.layoutName(), layout, "the readable layout stays selected");
		expectTrue(model.hasLayout() == !layout.isEmpty() && model.speakers().isEmpty() == layout.isEmpty(),
			"only complete layouts are shown");
		expectFalse(model.customLayout(), "a bad angle never leaves a partial custom layout");
		model.setLayout("unknown");
		expectEqual(model.serialize(), text, "an ignored setter preserves even spacing");
		model.setLayout("7.1.4");
		expectTrue(model.error().isEmpty(), "an edit clears the error");
		expectEqual(model.serialize(), "Layout 7.1.4", "a named choice repairs the line");
	}
	expectFalse(model.load("Layout bad Bed -2dB"), "unknown layout with readable bed gain");
	model.setObjectsDb(1);
	expectEqual(model.serialize(), "Layout 7.1.4 Bed -2 dB Objects 1 dB", "an option edit supplies the missing layout");
	expectFalse(model.load("Speakers L -30 0 R 30 0 C 0 0 LFE 0 0 SL -110 0 SR 110 0 Gain -3dB LowFrequency 2 Bed 1dB"),
		"bad option after a complete speaker list");
	expectTrue(model.customLayout() && model.gainDb() == -3 && model.bedDb() == 1, "the readable fields survive");
	model.setLowFrequency(0.25);
	expectEqual(model.serialize(), "Speakers L -30 0 R 30 0 C 0 0 LFE 0 0 SL -110 0 SR 110 0 LowFrequency 0.25 Gain -3 dB Bed 1 dB",
		"repair keeps an explicit layout even when it matches 5.1");
}

TEST_CASE(EditorLogicTests, testSpatialObjectsCardModelDecimalPoint)
{
	const QLocale previous;
	const auto previousLocale = std::locale::global(std::locale("de-DE"));
	const auto restore = qScopeGuard([&] {
		std::locale::global(previousLocale);
		QLocale::setDefault(previous);
	});
	QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
	SpatialObjectsCardModel model;
	requireTrue(model.load("Layout 9.1.6  gAiN -2,75DB lowfrequency 0,125"), "decimal commas load");
	expectEqual(model.serialize(), "Layout 9.1.6 LowFrequency 0.125 Gain -2.75 dB", "the file always uses a point");
}
