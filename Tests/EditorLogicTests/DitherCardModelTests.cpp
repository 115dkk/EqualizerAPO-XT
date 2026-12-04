/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The Dither card: its model reads and writes through the engine's codec
	(filters/DitherCommand), so these checks pin the written bytes to the
	engine's canonical strings, the algorithm chips the card offers (no Off:
	the row's switch turns the line off), the depth chips (with the extra
	chip for a depth outside Auto/16/24), and what a line the engine refuses
	loads as. The card's row identity (kind, badge, icon) is pinned beside
	it.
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

	// The algorithm chips: no Off, because switching the line off is how
	// dither is turned off. Off cannot be chosen.
	const QList<DitherAlgorithm> algorithms = DitherCardModel::algorithmChoices();
	expectEqual(int(algorithms.size()), 3, "three algorithm chips");
	expectTrue(algorithms == QList<DitherAlgorithm>({ DitherAlgorithm::Tpdf, DitherAlgorithm::Njad,
		DitherAlgorithm::Naturalize }), "TPDF, NJAD, Naturalize in that order");
	model.setAlgorithm(DitherAlgorithm::Off);
	expectEqual(int(model.algorithm()), int(DitherAlgorithm::Njad), "Off is not a choice");
	expectTrue(model.depthApplies(), "the depth row stays live");
	expectEqual(model.serialize(), QStringLiteral("NJAD 16"), "and the line is unchanged");
}

TEST_CASE(EditorLogicTests, testDitherCardModelOffLine)
{
	// A "Dither: Off" line written outside the Editor: no algorithm chip is
	// checked, the depth row is greyed with auto shown, and the line stays as
	// it is until an algorithm is clicked.
	DitherCardModel model;
	expectTrue(model.load(QStringLiteral("Off")), "an Off line loads");
	expectTrue(model.error().isEmpty(), "the engine accepts it");
	expectTrue(model.hasAlgorithm(), "the algorithm token is read");
	expectFalse(DitherCardModel::algorithmChoices().contains(model.algorithm()),
		"and no algorithm chip stands for it");
	expectFalse(model.depthApplies(), "the depth row is greyed");
	expectTrue(model.hasDepth() && model.depth() == 0, "showing auto");
	model.setDepth(16);
	expectEqual(int(model.depth()), 0, "a greyed row takes no depth");
	expectEqual(model.serialize(), QStringLiteral("Off"), "an untouched Off line is kept");

	// Clicking an algorithm writes it with the depth the card shows.
	model.setAlgorithm(DitherAlgorithm::Tpdf);
	expectTrue(model.depthApplies(), "the depth row comes alive");
	expectEqual(model.serialize(), QStringLiteral("TPDF auto"), "the algorithm with auto");

	// A depth written as "Off 24" is shown, greyed, and becomes the depth the
	// clicked algorithm writes.
	expectTrue(model.load(QStringLiteral("Off 24")), "Off with a depth loads");
	expectEqual(int(model.depth()), 24, "the written depth is held");
	expectFalse(model.depthApplies(), "and greyed");
	expectEqual(model.serialize(), QStringLiteral("Off"), "the engine writes Off without its depth");
	model.setAlgorithm(DitherAlgorithm::Naturalize);
	expectEqual(model.serialize(), QStringLiteral("Naturalize 24"), "choosing an algorithm writes the shown depth");

	// An Off line with a depth outside Auto/16/24 keeps that depth's chip.
	expectTrue(model.load(QStringLiteral("off 20")), "a lowercase Off with 20 bits loads");
	expectEqual(int(model.extraDepth()), 20, "the written depth has its chip");
	model.setAlgorithm(DitherAlgorithm::Njad);
	expectEqual(model.serialize(), QStringLiteral("NJAD 20"), "and the clicked algorithm writes it");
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
	// A line the engine refuses loads with the engine's message, and the card
	// keeps it until an edit writes a canonical line.
	for (const char* refused : { "", "Foo", "TPDF 40", "TPDF 7", "TPDF 24 extra", "TPDF twenty", "Off 99" })
	{
		DitherCardModel model;
		const QString text = QStringLiteral("'") + QLatin1String(refused) + QStringLiteral("'");
		expectFalse(model.load(QLatin1String(refused)), "refused: " + text);
		expectFalse(model.error().isEmpty(), "the engine says why: " + text);
	}
	for (const char* accepted : { "TPDF auto", "Off", "Off 24", "njad 32", "Naturalize 20" })
	{
		DitherCardModel model;
		expectTrue(model.load(QLatin1String(accepted)), QStringLiteral("accepted: ") + QLatin1String(accepted));
		expectTrue(model.error().isEmpty(), QStringLiteral("no message: ") + QLatin1String(accepted));
	}

	// An unknown algorithm: no algorithm chip is checked, the depth row is
	// greyed, and the written depth is still shown.
	DitherCardModel model;
	expectFalse(model.load(QStringLiteral("Foo 16")), "an unknown algorithm is refused");
	expectFalse(model.hasAlgorithm(), "no algorithm is read");
	expectTrue(model.hasDepth(), "the depth token is still read");
	expectEqual(int(model.depth()), 16, "as 16 bits");
	expectFalse(model.depthApplies(), "the depth row is greyed without an algorithm");
	model.setDepth(24);
	expectEqual(int(model.depth()), 16, "a greyed row takes no depth");
	model.setAlgorithm(DitherAlgorithm::Tpdf);
	expectTrue(model.error().isEmpty(), "choosing an algorithm repairs the line");
	expectEqual(model.serialize(), QStringLiteral("TPDF 16"), "with the depth it showed");

	// An empty line has neither, and its depth reads as auto.
	expectFalse(model.load(QString()), "an empty line is refused");
	expectFalse(model.hasAlgorithm(), "it names no algorithm");
	expectTrue(model.hasDepth() && model.depth() == 0, "and no depth token, so auto");

	// A depth the engine refuses: no depth chip is checked until one is
	// chosen, or until an algorithm click settles it as auto.
	expectFalse(model.load(QStringLiteral("TPDF 40")), "40 bits are refused");
	expectTrue(model.hasAlgorithm(), "the algorithm is still read");
	expectEqual(int(model.algorithm()), int(DitherAlgorithm::Tpdf), "as TPDF");
	expectFalse(model.hasDepth(), "the depth is not");
	expectEqual(depthChoiceText(model), QStringList({ "0", "16", "24" }), "and gets no chip of its own");
	model.setDepth(24);
	expectEqual(model.serialize(), QStringLiteral("TPDF 24"), "a depth chip writes a whole line");
	expectTrue(model.error().isEmpty(), "and clears the message");
	expectFalse(model.load(QStringLiteral("TPDF 40")), "40 bits again");
	model.setAlgorithm(DitherAlgorithm::Njad);
	expectTrue(model.hasDepth() && model.depth() == 0, "an algorithm click settles the depth as auto");
	expectEqual(model.serialize(), QStringLiteral("NJAD auto"), "and writes it");

	// Too many tokens: both parts are read, and the line is still refused.
	expectFalse(model.load(QStringLiteral("Naturalize 20 extra")), "a third token is refused");
	expectTrue(model.hasAlgorithm() && model.hasDepth(), "both parts are read");
	expectEqual(int(model.extraDepth()), 20, "the written depth keeps its chip");
	model.setDepth(20);
	expectEqual(model.serialize(), QStringLiteral("Naturalize 20"), "a click on the checked chip writes the line");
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
