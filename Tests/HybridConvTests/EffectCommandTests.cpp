/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <string>

#include "filters/EffectCommands.h"
#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "../TestHarness.h"

namespace
{
test::HarnessAccess harness;

template<class Command>
void check(const std::wstring& key, const std::wstring& text, const std::wstring& canonical)
{
	Command parsed;
	std::wstring error = L"old";
	harness.require(Command::parse(key, text, parsed, &error) && error.empty(), "valid effect settings");
	harness.expect(parsed.serialize() == canonical, "canonical spelling, order, units and precision");
	Command roundTrip;
	harness.expect(Command::parse(key, canonical, roundTrip) && roundTrip.serialize() == canonical,
		"canonical settings survive a round trip");
	error = L"old";
	harness.expect(!Command::parse(key + L" 1", text, parsed, &error) && error.empty(),
		"the codec declines a foreign key without diagnosing it");
}

TEST_CASE(EffectCommandTests, missingSettingsKeepTheirDefaults)
{
	check<ContourCommand>(L"Contour", L"", L"Amount=50% Frequency=3500Hz");
	check<BassShapeCommand>(L"BassShape", L" ", L"Mode=Deep Amount=30%");
	check<TrebleLiftCommand>(L"TrebleLift", L"", L"Amount=30% Frequency=8000Hz");
	check<HarmonicsCommand>(L"Harmonics", L"", L"Amount=30% Drive=0dB From=3000Hz");
	check<StereoWidthCommand>(L"StereoWidth", L"", L"Width=130% Above=0Hz");
}

TEST_CASE(EffectCommandTests, settingsIgnoreOrderAndCaseAndKeepValuesBeyondTheKnob)
{
	check<ContourCommand>(L"Contour", L" FREQUENCY=12,5kHz\tamount=150,25 ", L"Amount=150.25% Frequency=12500Hz");
	check<BassShapeCommand>(L"BassShape", L"Amount=123% mode=pUnCh", L"Mode=Punch Amount=123%");
	check<BassShapeCommand>(L"BassShape", L"COMPRESSION=37,5 Amount=50", L"Mode=Deep Amount=50% Compression=37.5%");
	check<BassShapeCommand>(L"BassShape", L"Compression=0% Amount=50%", L"Mode=Deep Amount=50%");
	check<TrebleLiftCommand>(L"TrebleLift", L"frequency=12345.6789123", L"Amount=30% Frequency=12345.67891Hz");
	check<HarmonicsCommand>(L"Harmonics", L"FROM=0HZ dRiVe=-7,5DB Amount=0", L"Amount=0% Drive=-7.5dB From=0Hz");
	check<StereoWidthCommand>(L"StereoWidth", L"above=3,5KHZ WIDTH=250", L"Width=250% Above=3500Hz");
}

TEST_CASE(EffectCommandTests, theFactoryReportsTheReasonForEachMalformedSetting)
{
	struct BadLine { const wchar_t* key; const wchar_t* text; const wchar_t* reason; };
	const BadLine cases[] = {
		{L"Contour", L"Amount", L"key=value"}, {L"Contour", L"=2", L"key=value"},
		{L"Contour", L"Amount=", L"key=value"}, {L"Contour", L"Amount=1=2", L"key=value"},
		{L"Contour", L"Mode=Deep", L"unknown"}, {L"BassShape", L"Mode=Soft", L"Deep or Punch"},
		{L"BassShape", L"amount=1 AMOUNT=2", L"more than once"}, {L"BassShape", L"Compression=-1", L"negative"},
		{L"TrebleLift", L"Compression=10", L"unknown"},
		{L"TrebleLift", L"Amount=50Hz", L"finite"}, {L"TrebleLift", L"Frequency=0", L"positive"},
		{L"Contour", L"Frequency=-1", L"positive"}, {L"Contour", L"Frequency=5%", L"finite"},
		{L"Harmonics", L"From=-1Hz", L"negative"}, {L"Harmonics", L"Amount=-1%", L"negative"},
		{L"Harmonics", L"From=1e307kHz", L"finite"}, {L"Harmonics", L"Amount=nan", L"finite"},
		{L"Harmonics", L"Drive=3%", L"dB"}, {L"Harmonics", L"Drive=inf", L"dB"},
		{L"Harmonics", L"Drive=1 Amount=2 drive=1", L"more than once"}, {L"Contour", L"Drive=3dB", L"unknown"},
		{L"StereoWidth", L"Above=-20", L"negative"}, {L"StereoWidth", L"Width=inf", L"finite"},
		{L"StereoWidth", L"Width=-2", L"negative"}, {L"StereoWidth", L"Amount=50", L"unknown"}
	};
	FilterEngine engine;
	for (const auto& line : cases)
	{
		std::wstring key = line.key, text = line.text;
		ConfigLine input{engine, L"", key, text};
		const auto result = config::readEffect(input);
		harness.expect(result.kind == LineOutcome::Kind::Malformed && result.reason.find(line.reason) != std::wstring::npos,
			"a claimed but invalid line reports its specific problem");
	}
}

TEST_CASE(EffectCommandTests, neutralCommandsProduceNoFilterAndForeignKeysAreNotConsumed)
{
	FilterEngine engine;
	for (std::wstring key : {L"Contour", L"BassShape", L"TrebleLift", L"Harmonics", L"StereoWidth"})
	{
		std::wstring text = key == L"StereoWidth" ? L"Width=100%" : L"Amount=0%";
		if (key == L"BassShape")
			text += L" Mode=Punch";
		ConfigLine input{engine, L"", key, text};
		const auto result = config::readEffect(input);
		harness.expect(result.kind == LineOutcome::Kind::Consumed && result.filters.empty(), "neutral means dry");
	}
	std::wstring key = L"contour", text = L"not settings";
	ConfigLine input{engine, L"", key, text};
	harness.expect(config::readEffect(input).kind == LineOutcome::Kind::NotMine, "command case matters");
}
}
