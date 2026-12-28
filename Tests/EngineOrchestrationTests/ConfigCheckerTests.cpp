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
	expectAt(report, 3, Error, L"Copy:");
	for (int line : {4, 5, 6})
		expectAt(report, line, Error, L"colon is missing");
	expectAt(report, 7, Error, L"Filter: ON PK");
	expectAt(report, 8, Error, L"Preamp:");
	expectAt(report, 9, Error, L"GraphicEQ:");
	expectAt(checkText("Equalizer: 125 3"), 1, Error, L"GraphicEQ:");
	expectAt(report, 10, Warning, L"Start it with #");
	for (const std::string word : {"EQ", "PK", "Peak", "Peaking", "LowShelf", "HighShelf", "LowPass", "HighPass",
		"Notch", "Gain", "Compressor", "Limiter", "Reverb", "Echo", "Balance", "Mute", "Crossfeed", "Bass", "Treble"})
	{
		if (!FilterFactoryRegistry::knownConfigCommands().contains(text::fromUtf8(word)))
			expectAt(checkText(word + ": 1"), 1, Error, L"no command");
	}
	clean("Filter Settings file\nRoom EQ V5\ndated: yesterday\nNotes:\nMore notes here\n\nEqualiser: Generic\n"
		"Equalizer: Generic\nNo measurement\nAverage SPL\nMeasurement name\nTarget curve\nPreamp: -6 dB\n# EndIf");
}

TEST_CASE(ConfigCheckerTests, testFilterGrammar)
{
	const auto report = checkText("Filter bank: ON LP Fc 100 Hz\nFilter: PK Fc 200 Hz\nFilter: on LP Fc 100 Hz\n"
		"Filter: ON HP Fc 100 Hz Gain 1 dB\nFilter: ON BP Fc 500 Hz Gain -1 dB\n"
		"Filter: ON AP Order 1 Fc 100 Hz Q 1\nFilter: ON LS Fc 200 Hz Gain 2 dB BW Oct 1\n"
		"Filter: ON LP Fc 100 Hz Order 1\nFilter: ON LP 12dB Fc 100 Hz\nFilter: ON LP Fc 100 Hz Width 2\n");
	expectAt(report, 1, Error, L"as a Filter line");
	for (int line : {2, 3})
		expectAt(report, line, Error, L"ON in capitals");
	expectAt(report, 4, Error, L"ignores gain");
	expectAt(report, 5, Error, L"ignores Gain");
	expectAt(report, 6, Error, L"ignores width");
	expectAt(report, 7, Error, L"ignores bandwidth");
	expectAt(report, 8, Error, L"ignores order");
	expectAt(report, 9, Error, L"ignores slope");
	expectAt(report, 10, Error, L"Width");
	clean("Filter 1: OFF PK\nFilter2: ON None\nFilter: ON HP Fc 200Hz Gain 0 dB\n"
		"Filter: ON BP Fc 200Hz Gain 0 dB\nFilter: ON Modal Fc 100H z Gain 3 dB Q 5 T60 target 100 ms\n"
		"Filter: ON PK Fc `500*2` Hz Gain `-2*3` dB Q 1.23456789\nFilter: ON LS 6dB Fc 50Hz Gain 1dB");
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
