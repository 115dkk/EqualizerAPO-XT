/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Round-trip tests for the shared "Liveprog:" config-line codec
	(filters/liveprog/LiveprogCommand.{h,cpp}) and the EEL script header
	parser (filters/liveprog/LiveprogScript.{h,cpp}), which the engine
	factory and the Editor GUI both consume.
*/

#include <cmath>
#include <string>

#include "engine/IFilterFactory.h"
#include "filters/liveprog/LiveprogCommand.h"
#include "filters/liveprog/LiveprogFilterFactory.h"
#include "filters/liveprog/LiveprogScript.h"
#include "text/WideString.h"
#include "../TestHarness.h"

using std::wstring;

namespace
{
test::HarnessAccess harness;

const wchar_t* sampleScript()
{
	return L"desc: Bass booster\n"
		"// tags: bass, boost\n"
		"gain:0<-24,24,0.5>Volume gain (dB)\n"
		"freq:80<20,200,1>Cutoff (Hz)\n"
		"curve:0<0,2,1>{flat,pink,brown}Noise colour\n"
		"@init\n"
		"gain = -3;\n"
		"freq = 90;\n"
		"curve = 1;\n"
		"@sample\n"
		"spl0 = spl0 * 10^(gain/20);\n";
}
}

TEST_CASE(LiveprogCommandTests, testCommandRecognition)
{
	LiveprogCommand cmd;

	harness.expectTrue(
		LiveprogCommand::parse(L"Liveprog", L"scripts/bass.eel gain=-4 freq=80", cmd),
		"a complete Liveprog line is recognized");
	harness.expectTrue(cmd.scriptPath == L"scripts/bass.eel", "the script path is the first token");
	harness.expectTrue(cmd.parameterValues.size() == 2
		&& cmd.parameterValues[0].first == L"gain" && cmd.parameterValues[0].second == -4.0
		&& cmd.parameterValues[1].first == L"freq" && cmd.parameterValues[1].second == 80.0,
		"the assignments follow in written order");

	harness.expectFalse(
		LiveprogCommand::parse(L"Preamp", L"scripts/bass.eel", cmd),
		"'Preamp' must not parse as Liveprog");
	harness.expectFalse(
		LiveprogCommand::parse(L"liveprog", L"scripts/bass.eel", cmd),
		"command match is case-sensitive");
}

TEST_CASE(LiveprogCommandTests, testParameterValidation)
{
	LiveprogCommand cmd;
	wstring error;

	harness.expectFalse(LiveprogCommand::parse(L"Liveprog", L"", cmd, &error),
		"an empty line is rejected");
	harness.expectFalse(LiveprogCommand::parse(L"Liveprog", L"   ", cmd, &error),
		"a whitespace-only line is rejected");
	harness.expectFalse(LiveprogCommand::parse(L"Liveprog", L"\"unterminated.eel", cmd, &error),
		"an unterminated quote is rejected");
	harness.expectFalse(LiveprogCommand::parse(L"Liveprog", L"bass.eel gain", cmd, &error),
		"an assignment without = is rejected");
	harness.expectFalse(LiveprogCommand::parse(L"Liveprog", L"bass.eel gain=-4 gain=-3", cmd, &error),
		"a parameter given twice is rejected");
	harness.expectFalse(LiveprogCommand::parse(L"Liveprog", L"bass.eel gain", cmd, &error),
		"leftover text after the path is rejected");

	// The grammar takes a decimal comma like every other command.
	harness.expectTrue(LiveprogCommand::parse(L"Liveprog", L"bass.eel gain=-4,5", cmd),
		"a decimal comma value parses");
	harness.expectTrue(cmd.parameterValues.size() == 1 && cmd.parameterValues[0].second == -4.5,
		"and reads as the point-spelled value");
}

TEST_CASE(LiveprogCommandTests, testSerializationAndRoundTrip)
{
	const wstring cases[] = {
		L"scripts/bass.eel",
		L"scripts/bass.eel gain=-4 freq=80",
		L"\"my scripts/bass booster.eel\" gain=0,5",
	};

	for (const wstring& parameters : cases)
	{
		LiveprogCommand first;
		harness.expectTrue(LiveprogCommand::parse(L"Liveprog", parameters, first),
			"round-trip input parses");
		const wstring serialized = first.serialize();

		LiveprogCommand second;
		harness.expectTrue(LiveprogCommand::parse(L"Liveprog", serialized, second),
			"serialized form parses");
		harness.expectTrue(second.scriptPath == first.scriptPath,
			"the path survives the round trip");
		harness.expectTrue(second.parameterValues.size() == first.parameterValues.size(),
			"the assignment count survives the round trip");
		for (size_t i = 0; i < first.parameterValues.size(); i++)
			harness.expectTrue(second.parameterValues[i].first == first.parameterValues[i].first
				&& second.parameterValues[i].second == first.parameterValues[i].second,
				"each assignment survives the round trip");
		harness.expectTrue(second.serialize() == serialized, "second serialization is identical");
	}
}

TEST_CASE(LiveprogCommandTests, testScriptHeaderParsing)
{
	LiveprogScriptInfo info;
	harness.expectTrue(LiveprogScript::parse(L"scripts/bass.eel",
		text::toUtf8(sampleScript()), info), "a script with @sample parses");
	harness.expectTrue(info.hasInitSection && info.hasSampleSection, "both sections are detected");
	harness.expectTrue(info.name == L"bass", "the name drops the folder and extension");
	harness.expectTrue(info.description == L"Bass booster", "the desc line is the description");
	harness.expectTrue(info.tags.size() == 2 && info.tags[0] == L"bass" && info.tags[1] == L"boost",
		"the tag list is split on commas");
	harness.expectTrue(info.parameters.size() == 3, "each header parameter line is a parameter");

	const LiveprogParameter& gain = info.parameters[0];
	harness.expectTrue(gain.key == L"gain" && gain.defaultValue == 0.0
		&& gain.minimum == -24.0 && gain.maximum == 24.0 && gain.step == 0.5
		&& gain.description == L"Volume gain (dB)", "the range parameter's fields");
	// The body assigns gain = -3, which is the current value until a config
	// line overrides it.
	harness.expectTrue(gain.value == -3.0, "the body assignment is the current value");

	const LiveprogParameter& curve = info.parameters[2];
	harness.expectTrue(curve.isList && curve.listOptions.size() == 3
		&& curve.listOptions[1] == L"pink" && curve.step == 1.0
		&& curve.value == 1.0, "the list parameter's fields and options");

	// A script without @sample is not a filter.
	const wchar_t* broken = L"desc: nothing\n@init\nspl0 = 0;\n";
	harness.expectFalse(LiveprogScript::parse(L"scripts/broken.eel", text::toUtf8(broken), info),
		"a script without @sample is rejected");
}

TEST_CASE(LiveprogCommandTests, testScriptSectionSplit)
{
	wstring initCode, sampleCode;
	LiveprogScript::sections(text::fromUtf8(text::toUtf8(sampleScript())), initCode, sampleCode);
	harness.expectTrue(initCode.find(L"gain = -3;") != wstring::npos,
		"the @init body holds the script's setup lines");
	harness.expectTrue(initCode.find(L"@sample") == wstring::npos,
		"the @init body stops before the @sample line");
	harness.expectTrue(sampleCode.find(L"spl0 = spl0 * 10^(gain/20);") != wstring::npos,
		"the @sample body holds the per-frame code");
	harness.expectTrue(sampleCode.find(L"@init") == wstring::npos,
		"the @sample body carries no other section marker");
}

TEST_CASE(LiveprogCommandTests, testFactoryOutcomes)
{
	// The factory reads the script through the judged path reference; without
	// a written script on disk the header check fails the line, which is the
	// outcome this test asserts. The parse side is covered above.
	LiveprogFilterFactory factory;

	wstring command = L"Liveprog";
	wstring parameters = L"definitely-missing-script.eel";
	LineOutcome outcome = factory.createFilter(L"LiveprogCommandTests.txt", command, parameters);
	harness.expectTrue(outcome.kind == LineOutcome::Kind::Malformed && !outcome.reason.empty(),
		"a missing script is malformed with a reason");

	command = L"Preamp";
	parameters = L"scripts/bass.eel";
	outcome = factory.createFilter(L"LiveprogCommandTests.txt", command, parameters);
	harness.expectTrue(outcome.kind == LineOutcome::Kind::NotMine, "another command is not the factory's");
}
