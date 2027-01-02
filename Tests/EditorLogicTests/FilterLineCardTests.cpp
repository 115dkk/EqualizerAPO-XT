/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EditorLogicTestSupport.h"

#include <QString>

#include "Editor/widgets/cards/CardEditors.h"
#include "Editor/widgets/cards/FilterLineCard.h"

// This suite links the selection policy without the widgets.
std::span<const CardEditors::Entry> CardEditors::entries()
{
	static constexpr Entry cards[] = {
		{ "Filter", [](FilterTable*, const QString&, const QString&) -> IFilterGUI* { return nullptr; },
			false, acceptsFilterLine },
	};
	return cards;
}

TEST_CASE(EditorLogicTests, testFilterLineCardDecidesPerLine)
{
	expectTrue(filterLineCard(QStringLiteral("Filter"), QStringLiteral("ON PK Fc 1000 Hz Gain 3 dB Q 1")) == FilterLineCard::None,
		QStringLiteral("a peaking biquad opens no card"));
	expectTrue(filterLineCard(QStringLiteral("Filter"), QStringLiteral("ON LSC Fc 100 Hz Gain 4 dB")) == FilterLineCard::None,
		QStringLiteral("a shelf opens no card"));
	expectTrue(filterLineCard(QStringLiteral("Filter"), QStringLiteral("ON AP Fc 100 Hz Q 0.707")) == FilterLineCard::AllPass,
		QStringLiteral("an all-pass opens the all-pass card"));
	expectTrue(filterLineCard(QStringLiteral("Filter 2"), QStringLiteral("ON IIR Order 1 Coefficients 1 0 0.5 0")) == FilterLineCard::IirCoefficients,
		QStringLiteral("a numbered IIR coefficient line opens the coefficient card"));
	expectTrue(filterLineCard(QStringLiteral("Filter"), QStringLiteral("garbage")) == FilterLineCard::None,
		QStringLiteral("an unparsable line opens no card"));

	expectFalse(CardEditors::find(QStringLiteral("Filter"), QStringLiteral("ON PK Fc 1000 Hz Gain 3 dB Q 1")) != nullptr,
		QStringLiteral("a peaking line uses the legacy editor"));
	expectTrue(CardEditors::find(QStringLiteral("Filter 1"), QStringLiteral("ON AP Fc 100 Hz Q 0.707")) != nullptr,
		QStringLiteral("an all-pass line under a numbered key uses a card"));
	expectTrue(CardEditors::find(QStringLiteral("Filter"), QStringLiteral("ON IIR Order 1 Coefficients 1 0 0.5 0")) != nullptr,
		QStringLiteral("the card predicate accepts an IIR line"));
	expectTrue(CardEditors::find(QStringLiteral("NoSuchKeyword"), QString()) == nullptr,
		QStringLiteral("a keyword without an entry is not accepted"));
}
