/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Round-trip tests for the shared "LoudnessCorrection:" config-line codec
	(filters/loudnessCorrection/LoudnessCorrectionCommand.{h,cpp}), which the
	engine factory and the Editor GUI both consume.
*/

#include <string>

#include "filters/loudnessCorrection/LoudnessCorrectionCommand.h"
#include "filters/loudnessCorrection/LoudnessCorrectionFilter.h"
#include "../TestHarness.h"

using std::wstring;

namespace
{
test::HarnessAccess harness;

TEST_CASE(LoudnessCorrectionCommandTests, testCommandRecognition)
{
	LoudnessCorrectionCommand cmd;

	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"State 1 ReferenceLevel -20 ReferenceOffset 5 Attenuation 0.5", cmd),
		"a complete LoudnessCorrection line is recognized");
	harness.expectTrue(cmd.state, "parsed state");
	harness.expectTrue(cmd.referenceLevel == -20.0f, "parsed reference level");
	harness.expectTrue(cmd.referenceOffset == 5.0f, "parsed reference offset");
	harness.expectTrue(cmd.attenuation == 0.5f, "parsed attenuation");

	harness.expectFalse(
		LoudnessCorrectionCommand::parse(L"Preamp", L"State 1 ReferenceLevel 0 ReferenceOffset 0", cmd),
		"'Preamp' must not parse as LoudnessCorrection");
	harness.expectFalse(
		LoudnessCorrectionCommand::parse(L"loudnesscorrection", L"State 1 ReferenceLevel 0 ReferenceOffset 0", cmd),
		"command match is case-sensitive");
}

TEST_CASE(LoudnessCorrectionCommandTests, testParameterValidation)
{
	LoudnessCorrectionCommand cmd;

	// Attenuation is optional and falls back to full correction.
	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"State 0 ReferenceLevel 3 ReferenceOffset -2", cmd),
		"a line without Attenuation parses");
	harness.expectFalse(cmd.state, "parsed state 0");
	harness.expectTrue(cmd.attenuation == 1.0f, "missing attenuation defaults to 1.0");

	// The three other parameters are required.
	harness.expectFalse(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"ReferenceLevel 0 ReferenceOffset 0", cmd),
		"a line without State is rejected");
	harness.expectFalse(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"State 1 ReferenceOffset 0", cmd),
		"a line without ReferenceLevel is rejected");
	harness.expectFalse(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"State 1 ReferenceLevel 0", cmd),
		"a line without ReferenceOffset is rejected");

	// The grammar only accepts attenuation values between 0 and 1; anything
	// else fails the optional match and falls back like a missing parameter.
	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"State 1 ReferenceLevel 0 ReferenceOffset 0 Attenuation 2.5", cmd),
		"an out-of-range attenuation still parses the line");
	harness.expectTrue(cmd.attenuation == 1.0f, "out-of-range attenuation falls back to 1.0");

	// Audit #348 TD-42: the grammar takes a decimal comma, and wcstod used to
	// stop at it and read the attenuation as 0.
	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"State 1 ReferenceLevel 0 ReferenceOffset 0 Attenuation 0,5", cmd),
		"a decimal comma attenuation parses");
	harness.expectTrue(cmd.attenuation == 0.5f, "and reads as 0.5, not 0");
}

TEST_CASE(LoudnessCorrectionCommandTests, testSerialization)
{
	LoudnessCorrectionCommand cmd;
	cmd.state = true;
	cmd.referenceLevel = -20.0f;
	cmd.referenceOffset = 5.0f;
	cmd.attenuation = 1.0f;
	// The optional shelf and subsonic parameters are always written, so a
	// rewritten line carries its full meaning.
	harness.expectTrue(
		cmd.serialize() == L"State 1 ReferenceLevel -20 ReferenceOffset 5 Attenuation 1.0"
			L" LowShelfFreq 75 LowShelfSlope 0.52 LowShelfGainRatio 0.55"
			L" HighShelfFreq 10000 HighShelfSlope 0.9 HighShelfGainRatio 0.225"
			L" SubsonicState 0 SubsonicCutoff 25 SubsonicOrder 2 SubsonicQ 0.7071",
		"the defaults serialize after the historical parameters");

	cmd.attenuation = 0.35f;
	harness.expectTrue(
		cmd.serialize() == L"State 1 ReferenceLevel -20 ReferenceOffset 5 Attenuation 0.35"
			L" LowShelfFreq 75 LowShelfSlope 0.52 LowShelfGainRatio 0.55"
			L" HighShelfFreq 10000 HighShelfSlope 0.9 HighShelfGainRatio 0.225"
			L" SubsonicState 0 SubsonicCutoff 25 SubsonicOrder 2 SubsonicQ 0.7071",
		"fractional attenuation uses the shortest form");
}

// The optional shelf and subsonic parameters (ported from
// evoeram/equalizerAPO64 52e8faa4): a line without them keeps the hardcoded
// defaults, and provided values round-trip like the required ones.
TEST_CASE(LoudnessCorrectionCommandTests, testOptionalShelfAndSubsonicParameters)
{
	LoudnessCorrectionCommand cmd;

	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection", L"State 1 ReferenceLevel 0 ReferenceOffset 0", cmd),
		"a line without the optional parameters parses");
	harness.expectTrue(cmd.lowShelfFreq == 75.0 && cmd.lowShelfSlope == 0.52
		&& cmd.lowShelfGainRatio == 0.55 && cmd.highShelfFreq == 10000.0
		&& cmd.highShelfSlope == 0.9 && cmd.highShelfGainRatio == 0.225,
		"missing shelf parameters keep the hardcoded defaults");
	harness.expectTrue(!cmd.subsonicState && cmd.subsonicCutoff == 25.0
		&& cmd.subsonicOrder == 2 && cmd.subsonicQ == 0.7071,
		"missing subsonic parameters keep the hardcoded defaults");

	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection",
			L"State 1 ReferenceLevel 0 ReferenceOffset 0"
			L" LowShelfFreq 60 LowShelfSlope 0,7 LowShelfGainRatio 0.6"
			L" HighShelfFreq 9000 HighShelfSlope 1.1 HighShelfGainRatio 0.3"
			L" SubsonicState 1 SubsonicCutoff 30 SubsonicOrder 4 SubsonicQ 0,5", cmd),
		"a line with every optional parameter parses");
	harness.expectTrue(cmd.lowShelfFreq == 60.0 && cmd.lowShelfSlope == 0.7
		&& cmd.lowShelfGainRatio == 0.6 && cmd.highShelfFreq == 9000.0
		&& cmd.highShelfSlope == 1.1 && cmd.highShelfGainRatio == 0.3,
		"the shelf parameters are read, including decimal commas");
	harness.expectTrue(cmd.subsonicState && cmd.subsonicCutoff == 30.0
		&& cmd.subsonicOrder == 4 && cmd.subsonicQ == 0.5,
		"the subsonic parameters are read");

	// The cascade stays within the range the filter allocates for.
	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection",
			L"State 1 ReferenceLevel 0 ReferenceOffset 0 SubsonicOrder 99 SubsonicQ -1", cmd),
		"an out-of-range subsonic order still parses");
	harness.expectTrue(cmd.subsonicOrder == 8 && cmd.subsonicQ == 0.7071,
		"the order is clamped to 8 and a non-positive Q falls back to Butterworth");

	const wstring parameters = L"State 1 ReferenceLevel 0 ReferenceOffset 0"
		L" LowShelfFreq 60 SubsonicState 1 SubsonicCutoff 30 SubsonicOrder 4";
	LoudnessCorrectionCommand first;
	harness.expectTrue(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", parameters, first),
		"the round-trip input parses");
	LoudnessCorrectionCommand second;
	harness.expectTrue(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", first.serialize(), second),
		"the serialized form parses");
	harness.expectTrue(first.serialize() == second.serialize(),
		"serialize/parse round trip is stable");
}

// Only the values whose output cannot stay finite are rejected (PR 708
// review): a low-shelf gain ratio of 1 divides by zero in lowShelfFor, a
// shelf slope is the RBJ shelf "S" factor the BiQuad divides by, and a
// shelf frequency of 0 or below has no prewarped counterpart. Everything
// interpretable around them keeps parsing.
TEST_CASE(LoudnessCorrectionCommandTests, testNonFiniteShelfValuesAreRejected)
{
	LoudnessCorrectionCommand cmd;
	const wchar_t* rejections[] = {
		L"State 1 ReferenceLevel 0 ReferenceOffset 0 LowShelfGainRatio 1",
		L"State 1 ReferenceLevel 0 ReferenceOffset 0 LowShelfGainRatio 1.5",
		L"State 1 ReferenceLevel 0 ReferenceOffset 0 LowShelfSlope 0",
		L"State 1 ReferenceLevel 0 ReferenceOffset 0 HighShelfSlope 0",
		L"State 1 ReferenceLevel 0 ReferenceOffset 0 LowShelfFreq -5",
		L"State 1 ReferenceLevel 0 ReferenceOffset 0 HighShelfFreq 0",
	};
	for (const wchar_t* parameters : rejections)
	{
		const std::string label = "a line with LowShelfGainRatio/Slope or HighShelfFreq/Slope out of range is rejected ("
			+ std::to_string(&parameters - rejections + 1) + "/" + std::to_string(std::size(rejections)) + ")";
		harness.expectFalse(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", parameters, cmd), label);
	}

	// A fresh command: a rejected parse leaves the partial values behind, and
	// this line must be judged on its own words, not on the rejects' leftovers.
	LoudnessCorrectionCommand neighbours;
	harness.expectTrue(
		LoudnessCorrectionCommand::parse(L"LoudnessCorrection",
			L"State 1 ReferenceLevel 0 ReferenceOffset 0"
			L" LowShelfGainRatio 0.99 LowShelfSlope 0.1 HighShelfFreq 1", neighbours),
		"the interpretable neighbours of the rejected values still parse");}

// The cascade spreads Butterworth Q factors only when the line leaves the
// width out; naming one - even an invalid one, which falls back to the
// default - pins every section to it.
TEST_CASE(LoudnessCorrectionCommandTests, testSubsonicQGivenTracksTheLine)
{
	LoudnessCorrectionCommand cmd;
	const wstring base = L"State 1 ReferenceLevel 0 ReferenceOffset 0 SubsonicState 1 SubsonicCutoff 30";

	harness.expectTrue(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", base + L" SubsonicOrder 4", cmd),
		"a line without SubsonicQ parses");
	harness.expectTrue(!cmd.subsonicQGiven, "an omitted SubsonicQ counts as not given");

	harness.expectTrue(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", base + L" SubsonicOrder 4 SubsonicQ 0.5", cmd),
		"a line with SubsonicQ parses");
	harness.expectTrue(cmd.subsonicQGiven && cmd.subsonicQ == 0.5, "a given SubsonicQ counts as given");

	harness.expectTrue(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", base + L" SubsonicOrder 4 SubsonicQ -1", cmd),
		"an invalid SubsonicQ still parses");
	harness.expectTrue(!cmd.subsonicQGiven && cmd.subsonicQ == 0.7071,
		"an invalid SubsonicQ counts as not given and falls back to the default");
}

TEST_CASE(LoudnessCorrectionCommandTests, testRoundTrip)
{
	const wstring cases[] = {
		L"State 1 ReferenceLevel -20 ReferenceOffset 5 Attenuation 0.5",
		L"State 0 ReferenceLevel 0 ReferenceOffset 0 Attenuation 1.0",
		L"State 1 ReferenceLevel 12 ReferenceOffset -7",
	};

	for (const wstring& parameters : cases)
	{
		LoudnessCorrectionCommand first;
		harness.expectTrue(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", parameters, first), "round-trip input parses");
		wstring serialized = first.serialize();

		LoudnessCorrectionCommand second;
		harness.expectTrue(LoudnessCorrectionCommand::parse(L"LoudnessCorrection", serialized, second), "serialized form parses");
		harness.expectTrue(
			first.state == second.state && first.referenceLevel == second.referenceLevel
			&& first.referenceOffset == second.referenceOffset && first.attenuation == second.attenuation,
			"serialize/parse round trip is stable");
		harness.expectTrue(second.serialize() == serialized, "second serialization is identical");
	}
}

// Audit #348 TD-03: at the reference point the preamp was left unwritten, so
// initialize() derived the attenuation from an uninitialised double. The
// three volume regions are pinned here through the pure low-shelf function.
TEST_CASE(LoudnessCorrectionCommandTests, testLowShelfRegions)
{
	LoudnessCorrectionFilter::FilterParameters parameters;
	parameters.state = true;
	parameters.referenceLevel = -20.0f;
	parameters.referenceOffset = 0.0f;
	parameters.attenuation = 1.0f;

	const LoudnessCorrectionFilter::LowShelf at = LoudnessCorrectionFilter::lowShelfFor(parameters, -20.0);
	harness.expectTrue(at.gain == 0.0 && at.preAmp == 0.0,
		"at the reference point the low shelf applies no gain and no preamp");

	// 10 dB below the reference point: boost 10 * 0.55 / 0.45 dB, preamp = -boost.
	const LoudnessCorrectionFilter::LowShelf below = LoudnessCorrectionFilter::lowShelfFor(parameters, -30.0);
	harness.expectNear(below.gain, 10.0 * 0.55 / 0.45, 1e-12, "below the reference point the low shelf boosts");
	harness.expectNear(below.preAmp, -below.gain, 1e-12, "below the reference point the preamp makes room for the boost");

	// 10 dB above the reference point: a cut and no preamp.
	const LoudnessCorrectionFilter::LowShelf above = LoudnessCorrectionFilter::lowShelfFor(parameters, -10.0);
	harness.expectTrue(above.gain < 0.0, "above the reference point the low shelf cuts");
	harness.expectTrue(above.preAmp == 0.0, "above the reference point there is no preamp");

	// A reading back at the reference point after a lower one must not keep
	// the previous preamp (the update thread reused its variable).
	const LoudnessCorrectionFilter::LowShelf back = LoudnessCorrectionFilter::lowShelfFor(parameters, -20.0);
	harness.expectTrue(back.preAmp == 0.0, "returning to the reference point clears the preamp");
}

// Audit #348 open question (IFilter::initialize contract): a second
// initialize() assigned a new update thread over the running one, which is
// std::terminate. It now stops the first thread and starts over, so the
// second call's channel count is the one process() uses.
TEST_CASE(LoudnessCorrectionCommandTests, testInitializeTwice)
{
	LoudnessCorrectionFilter::FilterParameters parameters;
	// State 0: process() copies input to output over _channelCount channels and
	// initialize() starts no volume controller or update thread (audit #467
	// TD-61). Repeating it still has to replace the channel count.
	parameters.state = false;
	parameters.referenceLevel = -20.0f;
	LoudnessCorrectionFilter filter(parameters);

	const std::vector<wstring> stereo = filter.initialize(48000.0f, 4, {L"L", L"R"});
	harness.expectTrue(stereo.size() == 2, "the first initialize keeps two channels");
	const std::vector<wstring> threeChannels = filter.initialize(44100.0f, 4, {L"L", L"R", L"C"});
	harness.expectTrue(threeChannels.size() == 3, "a second initialize runs and keeps three channels");

	double inL[4] = {0.25, -0.5, 0.75, -1.0};
	double inR[4] = {0.1, 0.2, 0.3, 0.4};
	double inC[4] = {-0.1, -0.2, -0.3, -0.4};
	double outL[4] = {};
	double outR[4] = {};
	double outC[4] = {};
	double* input[3] = {inL, inR, inC};
	double* output[3] = {outL, outR, outC};
	filter.process(output, input, 4);

	// The copy covers the channel count of the second call, the third
	// channel included.
	bool unchanged = true;
	for (int c = 0; c < 3; c++)
		for (int n = 0; n < 4; n++)
			unchanged = unchanged && output[c][n] == input[c][n];
	harness.expectTrue(unchanged, "after the second initialize all three channels are processed");
}
}
