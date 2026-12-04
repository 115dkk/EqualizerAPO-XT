/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The Dither card: its model reads and writes through the engine's codec
	(filters/DitherCommand), so these checks pin the written bytes to the
	engine's canonical strings, the depth chips the card offers (with the
	extra chip for a depth outside Auto/16/24), and which lines open the card
	at all. The card's row identity (kind, badge, icon) is pinned beside it.
*/

#include <QString>
#include <QStringList>

#include "Editor/widgets/FilterCardKind.h"
#include "Editor/widgets/FilterCardModel.h"
#include "Editor/widgets/FilterCommandCatalog.h"
#include "Editor/widgets/cards/DitherCardModel.h"

#include "EditorLogicTestSupport.h"

namespace
{
QStringList depthChoiceText(const DitherCardModel& model)
{
	QStringList text;
	for (unsigned depth : model.depthChoices())
		text.append(QString::number(depth));
	return text;
}
}

TEST_CASE(EditorLogicTests, testDitherCardModelCanonicalText)
{
	// The engine's canonical strings come back byte for byte.
	for (const char* canonical : { "TPDF 24", "NJAD auto", "Naturalize 16", "Off" })
	{
		DitherCardModel model;
		expectTrue(model.load(QLatin1String(canonical)), QStringLiteral("loads ") + QLatin1String(canonical));
		expectEqual(model.serialize(), QLatin1String(canonical),
			QStringLiteral("round trip of ") + QLatin1String(canonical));
	}

	// Aliases, case and a missing depth are normalized on save, as the
	// engine normalizes them.
	DitherCardModel model;
	expectTrue(model.load(QStringLiteral("tpdf")), "a bare algorithm loads");
	expectEqual(int(model.algorithm()), int(DitherAlgorithm::Tpdf), "the algorithm is TPDF");
	expectEqual(int(model.depth()), 0, "a missing depth is auto");
	expectEqual(model.serialize(), QStringLiteral("TPDF auto"), "auto is written out");
	expectTrue(model.load(QStringLiteral("NotJustAnotherDither 16")), "the long NJAD alias loads");
	expectEqual(model.serialize(), QStringLiteral("NJAD 16"), "the alias is written in its short form");
	expectTrue(model.load(QStringLiteral("naturalizedither AUTO")), "the long Naturalize alias loads");
	expectEqual(model.serialize(), QStringLiteral("Naturalize auto"), "case is normalized");
}

TEST_CASE(EditorLogicTests, testDitherCardModelEditing)
{
	DitherCardModel model;
	expectTrue(model.load(QStringLiteral("TPDF auto")), "the picker template loads");
	expectEqual(depthChoiceText(model), QStringList({ "0", "16", "24" }), "the standard depth chips");
	expectEqual(int(model.extraDepth()), 0, "no extra depth chip");
	expectTrue(model.depthApplies(), "the depth row is live while an algorithm is selected");

	model.setAlgorithm(DitherAlgorithm::Njad);
	model.setDepth(16);
	expectEqual(model.serialize(), QStringLiteral("NJAD 16"), "the chips write the canonical line");

	// Off greys the depth row but keeps its choice, so choosing an algorithm
	// again writes the depth the card still shows.
	model.setAlgorithm(DitherAlgorithm::Off);
	expectFalse(model.depthApplies(), "the depth row is greyed while Off is selected");
	expectEqual(model.serialize(), QStringLiteral("Off"), "Off writes no depth");
	model.setAlgorithm(DitherAlgorithm::Naturalize);
	expectEqual(model.serialize(), QStringLiteral("Naturalize 16"), "the kept depth comes back");

	// A depth written as "Off 24" is shown, greyed, and survives Off.
	expectTrue(model.load(QStringLiteral("Off 24")), "Off with a depth loads");
	expectEqual(int(model.depth()), 24, "the written depth is held");
	expectFalse(model.depthApplies(), "and greyed");
	model.setAlgorithm(DitherAlgorithm::Tpdf);
	expectEqual(model.serialize(), QStringLiteral("TPDF 24"), "choosing an algorithm writes it");
}

TEST_CASE(EditorLogicTests, testDitherCardModelWrittenDepth)
{
	// A depth outside Auto/16/24 is one extra chip, checked, so the card
	// never hides what the file says.
	DitherCardModel model;
	expectTrue(model.load(QStringLiteral("Naturalize 20")), "a 20-bit line loads");
	expectEqual(depthChoiceText(model), QStringList({ "0", "16", "24", "20" }),
		"the written depth follows the standard chips");
	expectEqual(int(model.extraDepth()), 20, "the extra chip is the written depth");
	expectEqual(int(model.depth()), 20, "and it is the selected one");
	expectEqual(model.serialize(), QStringLiteral("Naturalize 20"), "an untouched line keeps its depth");

	// Changing the algorithm keeps it; choosing another depth removes it.
	model.setAlgorithm(DitherAlgorithm::Tpdf);
	expectEqual(model.serialize(), QStringLiteral("TPDF 20"), "the algorithm changes alone");
	expectEqual(int(model.extraDepth()), 20, "the extra chip stays while its depth is selected");
	model.setDepth(24);
	expectEqual(model.serialize(), QStringLiteral("TPDF 24"), "another chip writes its depth");
	expectEqual(depthChoiceText(model), QStringList({ "0", "16", "24" }), "the extra chip is gone");
	expectEqual(int(model.extraDepth()), 0, "for good");
	model.setDepth(20);
	expectEqual(int(model.depth()), 24, "a depth no chip offers cannot be set");

	// The engine's bounds: 8 and 32 are depths, 33 is not.
	expectTrue(model.load(QStringLiteral("TPDF 8")), "8 bits load");
	expectEqual(int(model.extraDepth()), 8, "and get their own chip");
	expectTrue(model.load(QStringLiteral("TPDF 32")), "32 bits load");
	expectEqual(int(model.extraDepth()), 32, "and get their own chip");
}

TEST_CASE(EditorLogicTests, testDitherCardModelRefusedLines)
{
	// A line the engine refuses does not open the card (the raw body shows it
	// as written), and loading it holds nothing that could be written back.
	for (const char* refused : { "", "Foo", "TPDF 40", "TPDF 7", "TPDF 24 extra", "TPDF twenty" })
	{
		expectFalse(DitherCardModel::accepts(QLatin1String(refused)),
			QStringLiteral("refused: '") + QLatin1String(refused) + QStringLiteral("'"));
		DitherCardModel model;
		expectFalse(model.load(QLatin1String(refused)),
			QStringLiteral("does not load: '") + QLatin1String(refused) + QStringLiteral("'"));
	}
	for (const char* accepted : { "TPDF auto", "Off", "Off 24", "njad 32", "Naturalize 20" })
		expectTrue(DitherCardModel::accepts(QLatin1String(accepted)),
			QStringLiteral("accepted: ") + QLatin1String(accepted));
}

TEST_CASE(EditorLogicTests, testDitherCardRowIdentity)
{
	// The row a Dither line becomes: its own card kind and the catalog's
	// identity, with no summary echo (the chips show the parameters).
	expectEqual(filterCardKindType(FilterCardKind::Dither), QStringLiteral("dither"), "the kind's type string");
	expectEqual(int(filterCardKindFromType(QStringLiteral("dither"))), int(FilterCardKind::Dither),
		"the type string names the kind");

	const FilterCardDescriptor descriptor = FilterCardModel::describeLine(QStringLiteral("Dither: TPDF auto"));
	expectEqual(int(descriptor.kind), int(FilterCardKind::Dither), "a Dither line is a Dither card");
	expectEqual(descriptor.badge, QStringLiteral("DTH"), "badge");
	expectEqual(descriptor.title, QStringLiteral("Dither"), "title");
	expectEqual(descriptor.color, QStringLiteral("#64748b"), "the Include row's neutral");
	expectTrue(descriptor.summary.isEmpty(), "the header does not echo the parameters");
	expectEqual(FilterCardModel::badgeIconResource(descriptor.type, descriptor.badge),
		FilterCommandCatalog::iconResource("dither-steps"), "the dither pictogram");

	const FilterCommandCatalog::CommandEntry* entry
		= FilterCommandCatalog::entryForKeyword(QStringLiteral("Dither"));
	requireTrue(entry != nullptr, "the catalog has a Dither row");
	expectFalse(entry->routeType, "Dither changes no channel routing");
	expectFalse(entry->channelSelectionTarget, "Dither runs on every output channel, whatever the selection");
}
