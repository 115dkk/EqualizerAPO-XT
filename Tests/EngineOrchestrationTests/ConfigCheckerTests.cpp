/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "ConfigCheck/ConfigChecker.h"
#include "ConfigCheck/ReadBack.h"
#include "filters/FilterFactoryRegistry.h"
#include "text/WideString.h"
#include "EngineOrchestrationTestSupport.h"

namespace
{
using namespace eapo::configcheck;
using enum Severity;
namespace fs = std::filesystem;

CheckReport checkText(const std::string& text)
{
	const auto path = testFilePath(L"checker.txt");
	const auto result = checkConfiguration({path, text, path});
	harness.require(result.readProblem.empty(), "check text: " + toNarrow(result.readProblem));
	return result;
}

void expectAt(const CheckReport& report, int line, Severity severity, const std::wstring& phrase)
{
	const bool present = std::any_of(report.findings.begin(), report.findings.end(), [&](const auto& finding) {
		return finding.line == line && finding.severity == severity && finding.message.find(phrase) != std::wstring::npos;
	});
	harness.expectTrue(present, "line " + std::to_string(line) + " should report " + toNarrow(phrase)
		+ ", got: " + toNarrow(describe(report.findings)));
}

void clean(const CheckReport& report)
{
	harness.expectTrue(report.readProblem.empty() && report.findings.empty(), "expected no findings: "
		+ toNarrow(report.readProblem + describe(report.findings)));
}

void clean(const std::string& text)
{
	clean(checkText(text));
}

fs::path sourceRoot()
{
	const fs::path source = fs::absolute(__FILE__);
	if (fs::exists(source))
		return source.parent_path().parent_path().parent_path();
	// MSBuild can pass just the source basename to cl. The suite also runs
	// from the solution directory and from its own output folder.
	auto path = fs::current_path();
	while (path != path.root_path() && !fs::exists(path / "EqualizerAPO.sln"))
		path = path.parent_path();
	return path;
}
}

TEST_CASE(ConfigCheckerTests, testCoverage)
{
	for (const auto& command : FilterFactoryRegistry::knownConfigCommands())
		if (!command.starts_with(L"EapoTest"))
			harness.expectTrue(readBackCoverage(command) != ReadBackCoverage::Missing, "missing read-back decision for " + toNarrow(command));
	harness.expectTrue(readBackCoverage(L"UnknownCommand") == ReadBackCoverage::Missing, "unknown commands need a decision");
	const auto copy = readBack(L"Copy", L"L=0.5*L + 0.5*R");
	harness.require(copy.has_value(), "Copy has a reading");
	harness.expectTrue(copy->reading == L"Copy: L=0.5*L" && copy->lost == std::vector<std::wstring>({L"+", L"0.5*R"}),
		"the unread words are in source order");
	harness.expectFalse(readBack(L"Filter 1", L"ON PK").has_value(), "rejected lines have no reading");
}

TEST_CASE(ConfigCheckerTests, testEngineErrors)
{
	const auto report = checkText("Preamp: loud\nEval: (\nPreamp: `1+(` dB\nIf: 1\n# Filter: nonsense\n");
	expectAt(report, 1, Error, L"The engine rejects this line: preamp");
	expectAt(report, 2, Error, L"expression could not be evaluated:");
	expectAt(report, 3, Error, L"expression could not be evaluated");
	expectAt(report, 4, Error, L"no EndIf");
	clean("Preamp: -1 dB\nEval: x=2\nPreamp: `-x` dB\n# Eval: (\n  # Preamp: `\n");
	const auto missing = checkConfiguration({testFilePath(L"checker-not-here.txt")});
	harness.expectTrue(!missing.readProblem.empty() && missing.findings.empty(), "a read problem is not a finding");
}

TEST_CASE(ConfigCheckerTests, testUnclaimedLines)
{
	const auto report = checkText("preamp: -6 dB\nPrmeap: -3 dB\nCpy: L=R\nPreamp -3 dB\nEndIf\nElse\nPEQ 1: ON PK\n"
		"Volume: 10\nEqualizer 1: 20 2\nthis is prose\n");
	expectAt(report, 1, Error, L"Preamp:");
	expectAt(report, 2, Error, L"Preamp:");
	expectAt(report, 3, Warning, L"does nothing");
	for (int line : {4, 5, 6})
		expectAt(report, line, Error, L"colon is missing");
	expectAt(report, 7, Error, L"Filter: ON PK");
	expectAt(report, 8, Error, L"Preamp:");
	expectAt(report, 9, Error, L"GraphicEQ:");
	expectAt(checkText("Equalizer: 125 3"), 1, Error, L"GraphicEQ:");
	expectAt(report, 10, Warning, L"Start it with #");
	for (const std::string word : {"EQ", "PK", "Peak", "Peaking", "LowShelf", "HighShelf", "LowPass", "HighPass",
		"Notch", "Gain", "Reverb", "Echo", "Balance", "Mute", "Crossfeed", "Bass", "Treble"})
	{
		if (!FilterFactoryRegistry::knownConfigCommands().contains(text::fromUtf8(word)))
			expectAt(checkText(word + ": 1"), 1, Error, L"no command");
	}
	clean("Filter Settings file\nRoom EQ V5\ndated: yesterday\nNotes:\nMore notes here\n\nEqualiser: Generic\n"
		"Equalizer: Generic\nNo measurement\nAverage SPL\nMeasurement name\nTarget curve\nPreamp: -6 dB\n# EndIf");
}

TEST_CASE(ConfigCheckerTests, testDynamics)
{
	clean("Compressor: Threshold -16 dB\nCompressor: Ratio 4:1 threshold -16,5 DB Release 80\nLimiter: Ceiling -1dB\n"
		"Limiter: Ceiling +3 dB Release 0 ms\nPreamp: -3 dB");
	// The parser refuses the whole line for one word it does not know, so the
	// engine's own reason is what the writer needs.
	const auto report = checkText("Limiter: Threshold -3 dB\nCompressor: Threshold -16 dB Knee 6 dB\n"
		"Compressor: Ratio 3\nlimiter: Ceiling -3 dB\n");
	expectAt(report, 1, Error, L"the settings are Ceiling, Release");
	expectAt(report, 2, Error, L"unknown setting Knee");
	expectAt(report, 3, Error, L"Threshold is missing");
	expectAt(report, 4, Error, L"Limiter:");
}

TEST_CASE(ConfigCheckerTests, testFilterGrammar)
{
	const auto report = checkText("Filter bank: OFF LP Fc 100 Hz\nFilter: PK Fc 200 Hz\nFilter: on LP Fc 100 Hz\n"
		"Filter: ON HP Fc 100 Hz Gain 1 dB\nFilter: ON BP Fc 500 Hz Gain -1 dB\n"
		"Filter: ON AP Order 1 Fc 100 Hz Q 1\nFilter: ON LS Fc 200 Hz Gain 2 dB BW Oct 1\n"
		"Filter: ON LP Fc 100 Hz Width 2\n");
	expectAt(report, 1, Error, L"as a Filter line");
	for (int line : {2, 3})
		expectAt(report, line, Error, L"ON in capitals");
	expectAt(report, 4, Error, L"ignores gain");
	expectAt(report, 5, Error, L"ignores Gain");
	expectAt(report, 6, Error, L"ignores width");
	expectAt(report, 7, Error, L"ignores bandwidth");
	expectAt(report, 8, Error, L"Width");
	// An explicit order (or a dB/oct slope, which maps to one) on a cascaded
	// filter type is a supported reading now, not an ignored token.
	clean("Filter 1: OFF PK\nFilter2: ON None\nFilter: ON HP Fc 200Hz Gain 0 dB\n"
		"Filter: ON BP Fc 200Hz Gain 0 dB\nFilter: ON Modal Fc 100H z Gain 3 dB Q 5 T60 target 100 ms\n"
		"Filter: ON PK Fc `500*2` Hz Gain `-2*3` dB Q 1.23456789\nFilter: ON LS 6dB Fc 50Hz Gain 1dB\n"
		"Filter: ON LP Fc 100 Hz Order 1\nFilter: ON HP Fc 100 Hz Order 16\nFilter: ON LP 12dB Fc 100 Hz");
}

TEST_CASE(ConfigCheckerTests, testFilterLocale)
{
	const auto report = checkText("Filter: ON LP Fc 12.125 Hz\nFilter: ON LP Fc 10.000 Hz\n");
	expectAt(report, 1, Error, L"12125 Hz");
	expectAt(report, 2, Error, L"three decimal places");
	expectAt(checkText("Filter: ON LP Fc 1,234.5 Hz"), 1, Error, L"1.234 Hz");
	clean("Filter: ON LP Fc 8.000 Hz\nFilter: ON LS Fc 100 Hz Gain -10,0 dB\nFilter: ON LP Fc 1,250 Hz");
	clean("Filter: ON LP Fc 12.1250 Hz\nFilter: ON LP Fc 12.12 Hz\nFilter: ON LP Fc 1.125e3 Hz");
}

TEST_CASE(ConfigCheckerTests, testReadBack)
{
	const auto report = checkText("Copy: L=0.5*L + 0.5*R\nCopy: L=0.5*R*2\nCopy: L=0.5R\nCopy: L=1,5\n"
		"Delay: 1,000 samples\nPreamp: -6 dB extra\nPreamp: -6 dB # note\n"
		"LoudnessCorrection: State 1 ReferenceLevel 75 ReferenceOffset 0 Attenuation 50%\n"
		"LoudnessCorrection: State 1 ReferenceLevel 75.5 ReferenceOffset 0\n"
		"Filter: ON IIR Order 1 Coefficients 1 0 1 0 trailing\nIf: 1\nElse: x == 3\nEndIf: bad\n");
	expectAt(report, 1, Error, L"must not contain spaces");
	expectAt(report, 2, Error, L"Copy: L=1.0");
	expectAt(report, 3, Error, L"Copy: L=0.5");
	expectAt(report, 4, Error, L"channel number");
	expectAt(report, 5, Error, L"1 samples");
	expectAt(report, 6, Error, L"extra");
	expectAt(report, 7, Warning, L"line of its own");
	expectAt(report, 8, Error, L"50");
	expectAt(report, 9, Error, L"75.5");
	expectAt(report, 10, Error, L"trailing");
	expectAt(report, 12, Error, L"ElseIf");
	expectAt(report, 13, Error, L"bad");
	clean("Copy: L=1*L+0,5*R R=-3db*R\nDelay: 1.000 samples\nDelay: 0,5MS\nPreamp: -6 dBFS\n"
		"LoudnessCorrection: State 1 ReferenceLevel 75 ReferenceOffset 0 Attenuation 0,5\n"
		"Filter: ON IIR Order 1 Coefficients 1 0 1 0\nIf: 1\nElseIf: 0\nElse:\nEndIf:\n");
}

TEST_CASE(ConfigCheckerTests, testGraphicEQ)
{
	const auto report = checkText("GraphicEQ: 25,-6, 50,-3\nGraphicEQ: 25; -6 50 -3\nGraphicEQ: 0 3; 100 0\nGraphicEQ: 25 -6 50\n");
	expectAt(report, 1, Error, L"GraphicEQ: 25 50");
	expectAt(report, 2, Error, L"two numbers");
	expectAt(checkText("GraphicEQ: 25 -3;; 50 0"), 1, Error, L"two numbers");
	expectAt(report, 3, Error, L"above 0 Hz");
	expectAt(checkText("GraphicEQ: 100 1; -20 3"), 1, Error, L"above 0 Hz");
	clean("GraphicEQ: 0.5 0; 100 0; 200 -3");
	expectAt(report, 4, Error, L"50");
	clean("GraphicEQ: 50 Hz -6.12345678 dB; 25Hz -3dB\nGraphicEQ: 25 -3,25; 50 -1,5\nGraphicEQ: 25 -3 50 -1");
}

TEST_CASE(ConfigCheckerTests, testRouting)
{
	writeConfig(harness, L"checker-ir.wav", "not audio");
	const auto report = checkText("Channel: FL FR FC SW BL BR LEFT RIGHT CENTER\nChannel: L WRONG\nCopy: lower=L\nChannel: lower\n"
		"Channel: 0 129\nCopy: FL=L r=R\nMultiConvolution: BR=0 checker-ir.wav\nCopy: L=0.5\n"
		"Send: {01234567-89ab-cdef-0123-456789abcdef} L=UNKNOWN\n");
	expectAt(report, 1, Error, L"No channel is selected");
	for (const auto* name : {L"L", L"R", L"C", L"RL", L"RR", L"LFE"})
		expectAt(report, 1, Error, std::wstring(L"Did you mean \"") + name + L"\"");
	expectAt(report, 2, Error, L"WRONG");
	expectAt(report, 4, Error, L"capitals");
	expectAt(report, 5, Error, L"129");
	expectAt(report, 5, Error, L"\"0\"");
	expectAt(report, 6, Warning, L"\"FL\" creates");
	expectAt(report, 6, Warning, L"\"r\" creates");
	expectAt(report, 7, Warning, L"\"BR\" creates");
	expectAt(report, 8, Warning, L"L=0.5*L");
	expectAt(report, 9, Error, L"Send source channel");
	clean("Channel: C SUB RL RR SL SR 128\nNewChannel: C\nCopy: FL=L\nCopy: L=0.5*FL R=0\n"
		"MultiConvolution: FR=0 checker-ir.wav\nChannel: FR\nSend: {01234567-89ab-cdef-0123-456789abcdef} L=FR\n");
}

TEST_CASE(ConfigCheckerTests, testExpressions)
{
	const auto report = checkText("If: samplRate == 48000\nEndIf:\nEval: myGain=3\nIf: myGai == 3\nElseIf: x = 1\nEndIf:\n"
		"If: `1`\nEndIf:\nPreamp: `2 dB\nDevice: `deviceName`\n");
	expectAt(report, 1, Error, L"sampleRate");
	expectAt(report, 4, Error, L"myGain");
	expectAt(report, 5, Warning, L"assigns");
	expectAt(report, 7, Error, L"Backticks");
	expectAt(report, 9, Error, L"unmatched backtick");
	expectAt(report, 10, Error, L"Backticks");
	clean("If: sampleRate >= 1\nElseIf: deviceName == \"foo=bar\"\nEndIf:\nEval: myGain=2\nPreamp: `myGain` dB");
}

TEST_CASE(ConfigCheckerTests, testDeviceAndStage)
{
	int calls = 0;
	CheckRequest request{testFilePath(L"devices.txt"), "Device: ALL\nStage: PRE-MIX\n"};
	request.deviceStrings = [&] {
		calls++;
		return std::vector<std::wstring>{L"Speakers USB", L"B", L"C", L"D", L"E", L"F", L"G", L"H", L"Ninth"};
	};
	clean(checkConfiguration(request));
	harness.expectEqual(calls, 0, "Device all does not need a device list");
	request.content = "Device: \"Speakers\"\nDevice:\nStage:\nDevice: Speakers # comment\nDevice: Nowhere\nDevice: Unknown\n";
	const auto report = checkConfiguration(request);
	expectAt(report, 1, Error, L"quotes literally");
	expectAt(report, 2, Error, L"matches nothing");
	expectAt(report, 3, Error, L"matches nothing");
	expectAt(report, 4, Error, L"trailing #");
	expectAt(report, 5, Warning, L"Speakers USB");
	expectAt(report, 6, Warning, L"matches no device");
	harness.expectEqual(calls, 1, "both loads share one device list");
	harness.expectTrue(describe(report.findings).find(L"Ninth") == std::wstring::npos, "show at most eight names");
	request.content = "Device: Unknown; usb\nStage: post-mix";
	clean(checkConfiguration(request));
	request.deviceStrings = []() -> std::vector<std::wstring> { throw std::runtime_error("failed enumeration"); };
	const auto failed = checkConfiguration(request);
	harness.expectTrue(!failed.readProblem.empty() && failed.findings.empty(), "unexpected exceptions are reported without partial results");
}

TEST_CASE(ConfigCheckerTests, testLegacyPlugin)
{
	const auto plugin = writeConfig(harness, L"checker.dll", "not a plug-in");
	const std::string start = "VSTPlugin: Library \"" + text::toUtf8(plugin) + "\" ";
	const auto report = checkText(start + "ChunkData \"private\" dangling\n" + start + "InputChannels L,R\n"
		+ start + "OutputChannels L,R\n" + start + "StereoInput yes\n" + start + std::string(500, 'a') + "\n");
	expectAt(report, 1, Error, L"has no value");
	expectAt(report, 2, Error, L"InputChannels");
	expectAt(report, 3, Error, L"OutputChannels");
	expectAt(report, 4, Error, L"StereoInput 1");
	harness.expectTrue(describe(report.findings).find(L"private") == std::wstring::npos, "opaque state never appears in diagnostics");
	for (const auto& finding : report.findings)
		harness.expectTrue(finding.source.size() <= 160, "source excerpts are bounded");
	clean(start + "StereoInput 1 \"A parameter\" 0.5\n" + start + "Input Stereo InputChannels L,R Output Stereo OutputChannels L,R");
}

TEST_CASE(ConfigCheckerTests, testAcceptedFilterLabelsAndPunctuation)
{
	clean("Filter Bass: ON LP Fc 80 Hz\nFilter #1: ON LP Fc 80 Hz\nFilters: ON LP Fc 80 Hz\n"
		"Filter: ON PK Fc 80 Hz, Gain -2 dB; Q 1 .\nPreamp: -2 dB ,; .\nDelay: 2 ms ; .\nCopy: L=R ;");
	clean(text::toUtf8(L"Filter: ON LP Fc 1\u00a0200 Hz\nPreamp: 1\u00a0dB\nFilter: ON LP Fc 320\u00a0Hz"));
	expectAt(checkText("Filter Bass: invalid"), 1, Error, L"Filter Bass");
}

TEST_CASE(ConfigCheckerTests, testPunctuationAndDecimalMarks)
{
	clean("GraphicEQ: (25,-6.0); 50: -3; 80=2\nGraphicEQ: 25 -3.0, 50 0\n"
		"Delay: 1,000 ms\nFilter: ON LS Fc 200 Hz Gain -2,5 dB\nFilter: ON LP Fc 8.000 Hz");
	const auto report = checkText("GraphicEQ: 1,234 5; 100 2\nDelay: 1,250 samples\nFilter: ON LP Fc 8.000 Hz\n"
		"Filter: ON LP Fc 1,250 Hz\nDelay: 1,000 ms");
	expectAt(report, 1, Error, L"decimal mark");
	expectAt(report, 2, Error, L"decimal mark");
	expectAt(report, 3, Error, L"three decimal places");
	expectAt(report, 5, Error, L"decimal mark");
	clean("GraphicEQ: 25 -3,125; 100 1\nDelay: 0.125 samples\nFilter: ON LP Fc 1000 Hz");
}

TEST_CASE(ConfigCheckerTests, testAssignmentsUseParsedFactors)
{
	const std::string send = "Send: {01234567-89ab-cdef-0123-456789abcdef} ";
	clean("Copy: L=+R R=L++3dB*R\nCopy: L=0.00005*R R=1e6*L\n" + send + "L=+R R=L++3dB*R\n"
		+ send + "L=0.00005*R R=1e6*L");
	expectAt(checkText("Copy: L=R+"), 1, Error, L"Only part");
	expectAt(checkText(send + "L=R+"), 1, Error, L"Only part");
}

TEST_CASE(ConfigCheckerTests, testInlineComments)
{
	const auto report = checkText("Channel: L # left\nStage: pre-mix # x\nFilter: ON HP Fc 50 Hz # Gain -3 dB\n"
		"Copy: L=R R=L # swapped\nGraphicEQ: 25 -3 50 0 # x\n");
	harness.expectEqual(report.findings.size(), size_t{5}, "no extra diagnostics for comment words");
	for (int i = 1; i <= 5; i++)
		expectAt(report, i, Warning, L"line of its own");
	const auto errors = checkText("Copy: L=R R=L # was L=0.5*L\nGraphicEQ: 25 -3 50 0 # 10 3\nNewChannel: MIX # my mix\n"
		"Channel: WRONG # left\nStage: wrong # x\n");
	expectAt(errors, 1, Error, L"text after #");
	expectAt(errors, 2, Error, L"text after #");
	expectAt(errors, 3, Error, L"channel names");
	expectAt(errors, 4, Error, L"WRONG");
	expectAt(errors, 5, Error, L"unknown stage");
}

TEST_CASE(ConfigCheckerTests, testExpressionExceptions)
{
	const auto warning = checkText("If: v != 1\nEndIf:\n");
	expectAt(warning, 1, Warning, L"has no value here: == is false and != is true");
	harness.expectTrue(!warning.hasErrors() && describe(warning.findings).find(L"Did you mean") == std::wstring::npos,
		"an inequality can be true and short variable names get no guess");
	expectAt(checkText("If: v == 1\nEndIf:"), 1, Error, L"has no value here");
	const auto bad = checkText("Eval: unknown + (\n");
	expectAt(bad, 1, Error, L"could not be evaluated");
	harness.expectEqual(bad.findings.size(), size_t{1}, "a failed expression has no extra unset-variable finding");
	clean("Eval: \"a\\`b\"\nPreamp: `deviceName == \"High Definition Audio Device (USB)\" ? 0 : 999` dB\n"
		"Preamp: `connectionName == \"Speakers\" ? 0 : 999` dB\nPreamp: `deviceGuid == \"{01234567-89ab-cdef-0123-456789abcdef}\" ? 0 : 999` dB");
	const auto dependent = checkText("Eval: deviceName + (\nIf: connectionName + (\nEndIf:\nPreamp: `deviceGuid + (` dB");
	harness.expectFalse(dependent.hasErrors(), "device-dependent evaluation errors should never block the save");
	for (int i : {1, 2, 4})
		expectAt(dependent, i, Warning, L"could not be evaluated");
}

TEST_CASE(ConfigCheckerTests, testDevicePatternsAndIf)
{
	const auto groups = checkText("Device: \"Speakers\"; USB\nDevice: C#; Speakers # comment\nDevice: ASIO #bad; all\n");
	harness.expectEqual(groups.findings.size(), size_t{3}, "one warning per questionable pattern");
	expectAt(groups, 1, Warning, L"quotes literally");
	expectAt(groups, 2, Warning, L"trailing #");
	expectAt(groups, 3, Warning, L"trailing #");
	clean("Device: C#\nDevice: Speakers\nIf: 0\nDevice: all\nEndIf:\nDevice: USB");
	expectAt(checkText("Device: \"USB\"; bogus #no"), 1, Error, L"trailing #");
	expectAt(checkText("If: 0\nIf: 1\nEndIf:\nDevice: USB\nEndIf:\n"), 4, Error, L"Put the If inside the Device block");
	writeConfig(harness, L"device-child.txt", "Device: USB\n");
	const auto root = testFilePath(L"device-parent.txt");
	clean(checkConfiguration({root, "If: 0\nInclude: device-child.txt\nEndIf:", root, Extent::Tree}));
}

TEST_CASE(ConfigCheckerTests, testAllChannelNamesAreChecked)
{
	const auto missing = checkText("Copy: L=L+0.7*C+0.7*BL\nNewChannel: C 1X\nCopy: L=L+BL+FR+BL\n");
	expectAt(missing, 1, Error, L"\"BL\"");
	expectAt(missing, 1, Error, L"Did you mean \"RL\"");
	expectAt(missing, 2, Error, L"\"1X\" starts with a digit");
	expectAt(missing, 3, Error, L"\"FR\"");
	harness.expectEqual(missing.findings.size(), size_t{4}, "one finding per name, not just the first or one per layout");
	writeConfig(harness, L"routing-ir.wav", "placeholder");
	const auto cases = checkText("Copy: sub=L\nChannel: sub\nNewChannel: Mix Sum\nCopy: Mix=L\nMultiConvolution: Sum=0 routing-ir.wav\n");
	expectAt(cases, 2, Error, L"cannot select \"sub\"");
	expectAt(cases, 4, Error, L"second virtual channel");
	expectAt(cases, 5, Error, L"second virtual channel");
	clean("NewChannel: Mix\nCopy: MIX=L\nChannel: mix\nMultiConvolution: MIX=0 routing-ir.wav");
}

TEST_CASE(ConfigCheckerTests, testRoutingSpelling)
{
	writeConfig(harness, L"map-ir.wav", "placeholder");
	const auto report = checkText("Copy:\tL=R\nSend:\t{01234567-89ab-cdef-0123-456789abcdef} L=R\n"
		"MultiConvolution:\tL=0 map-ir.wav\nMultiConvolution: L=L map-ir.wav\nMultiConvolution: L=0.5 map-ir.wav\n"
		"Channel: 2ndL 1-2 7.1\nCopy: 2ndL=R L=1-2\nCopy: ALL=L\n");
	for (int i : {1, 2, 3})
		expectAt(report, i, Error, L"ordinary blanks");
	for (int i : {4, 5})
		expectAt(report, i, Error, L"not a mapping");
	for (const auto* token : {L"2NDL", L"1-2", L"7.1"})
		expectAt(report, 6, Error, token);
	expectAt(report, 7, Error, L"2ndL");
	expectAt(report, 7, Error, L"1-2");
	expectAt(report, 8, Warning, L"virtual channel");
	clean("Channel: 1 2\nCopy: 1=2\nMultiConvolution: L=0 map-ir.wav");
}

TEST_CASE(ConfigCheckerTests, testOtherChannelConsumers)
{
	const auto plugin = writeConfig(harness, L"checker-bus.dll", "not a plug-in");
	const std::string start = "VSTPlugin: Library \"" + text::toUtf8(plugin) + "\" ";
	const std::string send = "Send: {01234567-89ab-cdef-0123-456789abcdef} ";
	const auto report = checkText(start + "Input Stereo InputChannels BL,- Output Stereo OutputChannels -,FR\n"
		"Hilbert: Shift=FL Align=BR\n" + send + "FL=L BL=L l=R\n");
	expectAt(report, 1, Error, L"InputChannels channel \"BL\"");
	expectAt(report, 1, Error, L"OutputChannels channel \"FR\"");
	expectAt(report, 2, Error, L"Shift channel \"FL\"");
	expectAt(report, 2, Error, L"Align channel \"BR\"");
	for (const auto* name : {L"FL", L"BL", L"l"})
		expectAt(report, 3, Warning, std::wstring(L"Send names \"") + name + L"\"");
	clean(start + "Input Stereo InputChannels L,- Output Stereo OutputChannels -,R\nHilbert: Shift=L Align=R\n" + send + "MIX=R");
	clean(start + "StereoInput true\n" + start + "StereoInput false\n" + start + "ParamName Gain 0.5\n");
	expectAt(checkText(start + "Gain 0,5"), 1, Error, L"decimal comma");
	expectAt(checkText(start + "ParamName Gain 0,5"), 1, Error, L"decimal comma");
}

TEST_CASE(ConfigCheckerTests, testNotesVersusMissingColons)
{
	const auto notes = checkText("Bass left Dec 28\nEQ off L\nGain staging fixed\nIf needed, call me.\nChannel surfing tonight\nCpy: L=R\n");
	harness.expectEqual(notes.findings.size(), size_t{6}, "notes are not commands");
	for (int i = 1; i <= 6; i++)
		expectAt(notes, i, Warning, L"Start it with #");
	const auto commands = checkText("Include child.txt\nChannel L R\nStage pre-mix\nFilter ON PK\nDither TPDF\nDevice all\n"
		"Bass Dec 28 +3 dB\nEQ 120Hz\nGain 2.5 kHz\nEcho 5ms\nVolume 50%\nPEQ Q 3\n");
	for (int i = 1; i <= 6; i++)
		expectAt(commands, i, Error, L"colon is missing");
	for (int i = 7; i <= 12; i++)
		expectAt(commands, i, Error, L"no command");
	const auto branches = checkText("End:\nEndif:\nElif: 1\nElseif: 1\nElse If: 1\n");
	for (int i = 1; i <= 5; i++)
		expectAt(branches, i, Error, i <= 2 ? L"EndIf:" : L"ElseIf:");
	for (const wchar_t invisible : {L'\u200b', L'\u200c', L'\u200d', L'\u2060', L'\ufeff'})
		expectAt(checkText(text::toUtf8(std::wstring(L"Pre") + invisible + L"amp: -6 dB")), 1, Error, L"invisible character");
}

TEST_CASE(ConfigCheckerTests, testRecognitionAndEncoding)
{
	harness.expectTrue(checkText("preamp: -6 dB\nPEQ 1: ON PK\n").looksLikeConfiguration, "near misses count");
	harness.expectTrue(checkText("Preamp: 1\ntext\ntext\n# comment\n\n").looksLikeConfiguration, "blank lines and comments do not count");
	harness.expectFalse(checkText("Preamp: 1\ntext\ntext\ntext\n").looksLikeConfiguration, "a stray command in prose does not count");
	harness.expectFalse(checkText("If needed, call me.\n").looksLikeConfiguration, "a word that is also a command does not count");
	harness.expectFalse(checkText("volume: 11\n").looksLikeConfiguration, "nor does a single near miss");
	harness.expectFalse(checkText("# Preamp: 1\n\n").looksLikeConfiguration, "comments alone are not a configuration");
	for (bool big : {false, true})
	{
		std::string bytes;
		for (const char c : std::string("Preamp: -6 dB\n"))
		{
			bytes += big ? '\0' : c;
			bytes += big ? c : '\0';
		}
		for (bool bom : {false, true})
		{
			const auto result = checkText((bom ? (big ? "\xfe\xff" : "\xff\xfe") : "") + bytes);
			harness.expectTrue(result.looksLikeConfiguration && result.hasErrors(), "UTF-16 commands are recognized but rejected");
			harness.expectEqual(result.findings.size(), size_t{1}, "one file-wide finding");
			expectAt(result, 0, Error, L"Windows PowerShell 5.1");
		}
	}
	clean("\xef\xbb\xbfPreamp: -6 dB");
}

TEST_CASE(ConfigCheckerTests, testRootAndIncludes)
{
	const auto child = writeConfig(harness, L"checked-child.txt", "Preamp: bad\n");
	const auto root = writeConfig(harness, L"checked-root.txt", "NewChannel: MIX\nEval: level=1\nInclude: checked-mid.txt\nPreamp: bad\n");
	writeConfig(harness, L"checked-mid.txt", "Include: checked-child.txt\nInclude: checked-child.txt\n");
	writeConfig(harness, L"checked-deep.txt", "Preamp: invalid\n");
	CheckRequest request{child, "Channel: MIX\nCopy: L=MIX\nIf: level == 1\nEndIf:\nInclude: checked-deep.txt\n", root};
	const auto included = checkConfiguration(request);
	clean(included);
	harness.expectTrue(included.playing, "checked with the parent's variables and channels");
	request.extent = Extent::WithIncludes;
	const auto subtree = checkConfiguration(request);
	harness.expectEqual(subtree.findings.size(), size_t{1}, "only the child subtree is checked, without duplicates");
	expectAt(subtree, 1, Error, L"rejects");
	request.extent = Extent::File;
	request.root.clear();
	const auto alone = checkConfiguration(request);
	harness.expectFalse(alone.hasErrors() || alone.playing, "unknown context is not an error");
	for (int line : {1, 2, 3})
		expectAt(alone, line, Warning, L"including file");
	request.root = writeConfig(harness, L"checked-other.txt", "NewChannel: MIX\n");
	const auto outside = checkConfiguration(request);
	harness.expectTrue(outside.findings == alone.findings && !outside.playing, "a file not reached stands alone");
	request.root = root;
	request.content = "Channel: UNKNOWN\n";
	const auto repeated = checkConfiguration(request);
	harness.expectEqual(repeated.findings.size(), size_t{1}, "one finding for repeated includes");
	expectAt(repeated, 1, Error, L"UNKNOWN");
}

TEST_CASE(ConfigCheckerTests, testNewFindings)
{
	const auto before = checkText("  Preamp: bad\nplain text\n");
	const auto after = checkText("# moved\nplain text\nPreamp: bad\nPreamp: bad\nmore text\n");
	const auto added = newFindings(before.findings, after.findings);
	harness.requireEqual(added.size(), size_t{2}, "one extra copy and one new line");
	harness.expectTrue(added[0].line == 4 && added[1].line == 5, "new findings keep after's order");
	const auto description = describe(added);
	harness.expectTrue(description.starts_with(L"checker.txt:4: error: ") && description.find(L"\n    Preamp: bad\nchecker.txt:5: warning: ") != std::wstring::npos,
		"diagnostics show only the filename and indent the source");
	harness.expectTrue(describe({{Error, L"C:\\folder\\config.txt", 0, {}, L"Unreadable."}}) == L"config.txt: error: Unreadable.",
		"a finding about the whole file names no line");
}

TEST_CASE(ConfigCheckerTests, testShippedFiles)
{
	const auto folder = sourceRoot() / "Setup" / "config";
	harness.require(fs::is_directory(folder), "the shipped configurations are present");
	const auto root = (folder / "config.txt").wstring();
	for (const auto& file : fs::directory_iterator(folder))
		if (file.path().extension() == ".txt")
			clean(checkConfiguration({file.path().wstring(), {}, root, Extent::WithIncludes}));
}

TEST_CASE(ConfigCheckerTests, testWikiExamples)
{
	std::ifstream input(sourceRoot() / "Wiki" / "github-wiki" / "Configuration-reference.md");
	harness.require(input.is_open(), "the configuration reference is present");
	std::string line;
	std::string example;
	bool inside = false;
	int checked = 0;
	while (std::getline(input, line))
	{
		if (!line.starts_with("```"))
		{
			if (inside)
				example += line + "\n";
			continue;
		}
		inside = !inside;
		if (inside)
		{
			example.clear();
			continue;
		}
		// The grammar template and the branch skeleton with ellipses are
		// not executable examples. Comparisons in real Eval lines are.
		if (example.starts_with("Command: Parameters") || example.find("<") != std::string::npos
			|| example.find("\t...\n") != std::string::npos)
			continue;
		checked++;
		auto result = checkText(example);
		// Only file-open errors for the examples' external resources are
		// environment-dependent. Do not disregard other errors on those lines.
		std::erase_if(result.findings, [](const Finding& finding) {
			return finding.severity == Error && finding.message.starts_with(L"The engine rejects this line: The ")
				&& finding.message.find(L"\" could not be opened: ") != std::wstring::npos;
		});
		// The registry example reads a key that only an installation has.
		std::erase_if(result.findings, [](const Finding& finding) {
			return finding.message.find(L"Error while opening registry key") != std::wstring::npos;
		});
		// The Copy tutorial intentionally demonstrates writing a DC offset.
		// Pin that warning rather than making the checker miss the same input.
		if (example.find("Copy: 1=R R=0.5\n") != std::string::npos)
		{
			expectAt(result, 6, Warning, L"DC offset");
			harness.expectEqual(result.findings.size(), size_t{1}, "only the intentional constant is flagged");
		}
		else
			clean(result);
	}
	harness.expectTrue(checked >= 20, "the fenced examples were checked");
}
