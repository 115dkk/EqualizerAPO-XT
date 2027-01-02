/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The check load (EngineSetup::check): the engine reads a configuration with
	its own readers and reports what every line came to, and nothing runs. The
	tests hold it to that: lines behind a closed Device, If or Stage are read
	too, no filter is initialized, no plug-in is loaded, the text about to be
	saved stands in for the file, and the channel names on every line are the
	ones an ordinary load would have.
*/

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "engine/ConfigLoadTrace.h"
#include "Editor/widgets/ChannelFlow.h"
#include "runtime/ipc/SendRing.h"
#include "runtime/lifetime/ScopeExit.h"
#include "services/logging/Logging.h"

#include "EngineOrchestrationTestSupport.h"

namespace
{
struct CheckCollector : ConfigLoadTraceSink
{
	std::vector<ConfigLoadTraceEntry> entries;
	std::vector<ConfigLineFacts> lines;

	void addEntry(const ConfigLoadTraceEntry& entry) override
	{
		entries.push_back(entry);
	}

	void addLine(const ConfigLineFacts& line) override
	{
		lines.push_back(line);
	}

	const ConfigLineFacts* line(int number) const
	{
		const auto found = std::find_if(lines.cbegin(), lines.cend(),
			[number](const ConfigLineFacts& facts) { return facts.line == number; });
		return found == lines.cend() ? nullptr : &*found;
	}

	bool rejected(int number) const
	{
		return std::any_of(entries.cbegin(), entries.cend(), [number](const ConfigLoadTraceEntry& entry) {
			return entry.line == number && entry.kind == ConfigLoadTraceEntry::Kind::ParseError;
		});
	}
};

CheckCollector checkLoad(FilterEngine& engine, const std::wstring& path, const ConfigCheckLoad& check = {})
{
	CheckCollector collector;
	engine.setLoadTraceSink(&collector);
	EngineSetup setup = testEngineSetup(48000, 2, 2, 64, path);
	setup.check = check;
	engine.initialize(setup);
	engine.setLoadTraceSink(nullptr);
	return collector;
}

std::vector<ChannelFlowAtLine> editorFlow(const CheckCollector& check)
{
	std::vector<ChannelFlowLine> lines;
	for (const auto& facts : check.lines)
		lines.push_back({facts.command, facts.parameters});
	ChannelFlowContext context;
	context.deviceChannels = {L"L", L"R"};
	return computeChannelFlow(lines, context);
}

std::wstring besideThisProgram(const std::wstring& name)
{
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	const std::wstring program = path;
	return program.substr(0, program.find_last_of(L'\\') + 1) + name;
}

using Outcome = ConfigLineFacts::Outcome;
}

TEST_CASE(CheckLoadTests, testLinesBehindClosedGatesAreRead)
{
	const std::wstring path = writeConfig(harness, L"check-gates.txt",
		"Device: no such device\n"
		"Preamp: loud\n"
		"If: 1 == 2\n"
		"Delay: 5 fortnights\n"
		"ElseIf: nonsense(\n"
		"Preamp: -3 dB\n"
		"Else:\n"
		"Preamp: loud\n"
		"EndIf:\n"
		"Stage: pre-mix\n"
		"Preamp: loud\n");
	FilterEngine engine;
	const CheckCollector check = checkLoad(engine, path);

	for (const int line : {2, 4, 5, 8, 11})
		harness.expectTrue(check.rejected(line), "line " + std::to_string(line) + " is rejected although its gate is closed");
	harness.expectTrue(!check.rejected(6), "a correct line in a branch that is not taken is accepted");
	harness.require(check.line(6) != nullptr, "the accepted line is reported");
	harness.expectTrue(check.line(6)->outcome == Outcome::Produced, "and it made a filter");
	harness.expectEqual(static_cast<int>(check.lines.size()), 11, "every line is reported once");
}

TEST_CASE(CheckLoadTests, testLinesNoCommandClaimsAreReported)
{
	const std::wstring path = writeConfig(harness, L"check-unclaimed.txt",
		"preamp: -6 dB\n"
		"\n"
		"Preamp -6 dB\n"
		"# a comment: with a colon\n"
		"Preamp: `-2*3` dB\n");
	FilterEngine engine;
	const CheckCollector check = checkLoad(engine, path);

	harness.expectEqual(static_cast<int>(check.lines.size()), 4, "blank lines are not reported");
	harness.require(check.line(1) && check.line(3) && check.line(5), "the other lines are");
	harness.expectTrue(check.line(1)->outcome == Outcome::Unclaimed, "a command in another case is unclaimed");
	harness.expectTrue(check.line(1)->command == L"preamp", "and its key is given as written");
	harness.expectTrue(check.line(3)->outcome == Outcome::Unclaimed && check.line(3)->command.empty(),
		"a line without a colon is unclaimed and has no command");
	harness.expectTrue(check.line(5)->parameters == L" -6 dB", "expressions are replaced in the parameters");
	harness.expectTrue(check.line(5)->source == L"Preamp: `-2*3` dB", "the source stays as written");
}

TEST_CASE(CheckLoadTests, testNothingIsInitializedOrLoaded)
{
	const std::wstring plugin = besideThisProgram(L"TestVst2Plugin.dll");
	harness.require(GetFileAttributesW(plugin.c_str()) != INVALID_FILE_ATTRIBUTES, "TestVst2Plugin.dll is there");
	harness.require(GetModuleHandleW(L"TestVst2Plugin.dll") == nullptr, "and no earlier test left it loaded");
	writeConfig(harness, L"check-not-audio.wav", "this is not an impulse response");
	const std::wstring path = writeConfig(harness, L"check-side-effects.txt",
		"EapoTestThrowOnSetup: now\n"
		"VSTPlugin: Library \"" + toNarrow(plugin) + "\"\n"
		"VSTPlugin: Library \"" + toNarrow(plugin) + ".missing.dll\"\n"
		"Convolution: check-not-audio.wav\n"
		"Convolution: check-missing.wav\n");
	FilterEngine engine(testConfigCommands());
	const CheckCollector check = checkLoad(engine, path);

	harness.expectTrue(GetModuleHandleW(L"TestVst2Plugin.dll") == nullptr, "the plug-in's code did not run");
	harness.expectTrue(!check.rejected(1), "a filter whose set-up throws is not set up");
	harness.expectTrue(!check.rejected(2), "a plug-in that is there is accepted");
	harness.expectTrue(check.rejected(3), "a plug-in that is missing is rejected");
	harness.expectTrue(!check.rejected(4), "an impulse response is not opened as audio");
	harness.expectTrue(check.rejected(5), "a missing impulse response is rejected");
}

TEST_CASE(CheckLoadTests, testTheTextAboutToBeSavedStandsInForTheFile)
{
	const std::wstring child = writeConfig(harness, L"check-child.txt", "Preamp: -1 dB\n");
	const std::wstring root = writeConfig(harness, L"check-root.txt",
		"NewChannel: VC\n"
		"Include: check-child.txt\n");
	{
		FilterEngine engine;
		const CheckCollector check = checkLoad(engine, root, {child, "Copy: L=L+VC\nPreamp: loud\n"});
		harness.require(check.lines.size() == 4, "both files are read");
		harness.expectTrue(check.lines[1].file == child && check.lines[1].source == L"Copy: L=L+VC",
			"the included file's new text is read");
		harness.expectTrue(!check.rejected(1), "with the channel its parent created");
		harness.expectTrue(check.rejected(2), "and its broken line is found");
	}
	{
		FilterEngine engine;
		const std::wstring unborn = testFilePath(L"check-unborn.txt");
		const CheckCollector check = checkLoad(engine, unborn, {unborn, "Preamp: loud\n"});
		harness.expectEqual(static_cast<int>(check.lines.size()), 1, "a file that does not exist yet is checked too");
		harness.expectTrue(check.rejected(1), "from the text it is about to hold");
	}
}

TEST_CASE(CheckLoadTests, testAFileThatIncludesItselfIsReadOnce)
{
	// Two such lines would double the work at each of a hundred levels.
	const std::wstring loop = writeConfig(harness, L"check-loop.txt",
		"Eval: count = count + 1\n"
		"If: count < 3\n"
		"Include: check-loop.txt\n"
		"Include: check-loop.txt\n"
		"EndIf:\n"
		"Preamp: loud\n");
	{
		FilterEngine engine;
		const CheckCollector check = checkLoad(engine, loop);
		harness.expectEqual(static_cast<int>(check.lines.size()), 6, "a loop that an If ends is read once");
		harness.expectTrue(!check.rejected(3) && check.rejected(6), "and only its broken line is rejected");
	}
	const std::wstring endless = writeConfig(harness, L"check-endless.txt",
		"Preamp: -1 dB\nInclude: check-endless.txt\n");
	FilterEngine engine;
	harness.expectTrue(checkLoad(engine, endless).rejected(2), "a loop without an end is a mistake");
}

TEST_CASE(CheckLoadTests, testIncludesThatMultiplyAreCutShort)
{
	// Each file includes the next one twice, so the last would be read 2^24 times.
	for (int i = 0; i < 24; ++i)
	{
		const std::string next = "Include: check-many-" + std::to_string(i + 1) + ".txt\n";
		writeConfig(harness, L"check-many-" + std::to_wstring(i) + L".txt", next + next);
	}
	writeConfig(harness, L"check-many-24.txt", "Preamp: -1 dB\n");
	FilterEngine engine;
	checkLoad(engine, testFilePath(L"check-many-0.txt"));
	harness.expectTrue(engine.wasCheckCutShort(), "the check gives up and says so");
	FilterEngine small;
	checkLoad(small, testFilePath(L"check-many-20.txt"));
	harness.expectFalse(small.wasCheckCutShort(), "a file that is included sixteen times is no reason to");
}

TEST_CASE(CheckLoadTests, testACheckTouchesNoOneElse)
{
	// As the audio service would set it up: a Send line opens a ring there.
	const std::wstring path = writeConfig(harness, L"check-send.txt",
		"Send: {01234567-89ab-cdef-0123-456789abcdef} L=L\n");
	FilterEngine engine;
	EngineSetup setup = testEngineSetup(48000, 2, 2, 64, path);
	setup.host = EngineHost::Apo;
	setup.sharedModeEndpoint = true;
	setup.sendNamePrefix = L"Local\\EapoCheckLoadTest.";
	setup.check = ConfigCheckLoad{};
	engine.initialize(setup);
	harness.expectFalse(engine.actsAsSharedModeEndpoint(), "the engine is not the endpoint's");
	const HANDLE ring = OpenFileMappingW(FILE_MAP_READ, FALSE,
		eapo::ipc::send::mappingName(setup.sendNamePrefix, L"{01234567-89ab-cdef-0123-456789abcdef}").c_str());
	harness.expectTrue(ring == nullptr, "and no ring was opened");
	if (ring != nullptr)
		CloseHandle(ring);
	harness.expectTrue(engine.loadConfig(path), "the engine can load again at once");
}

TEST_CASE(CheckLoadTests, testChannelNamesMatchAnOrdinaryLoad)
{
	// Not audio: the line still declares its channels in an ordinary load.
	writeConfig(harness, L"check-silent.wav", "this is not an impulse response");
	const std::wstring path = writeConfig(harness, L"check-channels.txt",
		"Copy: SUB1=0.5*L+0.5*R L=L\n"
		"NewChannel: VC VD\n"
		"Channel: R SUB1\n"
		"MultiConvolution: L=0 XL=1 check-silent.wav\n"
		"SpatialObjects: Layout 5.1.4\n"
		"Copy: 2=L NEW=XL+VC\n"
		"Channel: ALL\n"
		"Preamp: -1 dB\n");
	FilterEngine ordinary;
	initializeEngine(ordinary, 48000, 2, 64, path);
	FilterEngine checked;
	const CheckCollector check = checkLoad(checked, path);

	harness.expectTrue(ordinary.loadingChannelNames() == checked.loadingChannelNames(),
		"the channels at the end are those of an ordinary load");
	harness.expectTrue(!check.rejected(6), "a channel that MultiConvolution declared can be read");
	harness.require(check.line(4) != nullptr, "the line after Channel: is reported");
	harness.expectTrue(*check.line(4)->selection == std::vector<std::wstring>({L"R", L"SUB1"}),
		"the selection on a line is the one the line above made");
}

TEST_CASE(CheckLoadTests, testEditorAndCheckLoadAgreeBeforeEveryLine)
{
	writeConfig(harness, L"flow-present.wav", "a check does not decode audio");
	const auto compare = [&](const std::string& config) {
		const auto path = writeConfig(harness, L"flow.txt", config + "Preamp: -1 dB\n");
		FilterEngine engine;
		const auto check = checkLoad(engine, path);
		const auto flow = editorFlow(check);
		harness.require(flow.size() == check.lines.size() && flow.size() > 1, "each command has a following line");
		for (size_t i = 0; i < flow.size(); ++i)
		{
			const auto& facts = check.lines[i];
			const auto position = config + "before line " + std::to_string(facts.line);
			harness.expect(flow[i].namesInScope == *facts.channelNames, "channel names " + position);
			harness.expect(flow[i].selected == *facts.selection, "selection " + position);
		}
	};
	compare("Channel: R\nChannel:\n");
	compare("Copy: V=L 3=R\n");
	compare("NewChannel: RL\nNewChannel: SL\n");
	compare("Channel: R\nMultiConvolution: Wet=0 3=1 flow-present.wav\nSpatialObjects: Layout 7.1.4\nChannel: ALL\n");
}

TEST_CASE(CheckLoadTests, testEditorApproximatesMultiConvolutionWithoutCheckingItsFile)
{
	const auto path = writeConfig(harness, L"flow-missing.txt",
		"MultiConvolution: Wet=0 flow-missing.wav\n"
		"MultiConvolution: Echo=1 \"" + toNarrow(testFilePath(L"flow-missing.wav")) + "\"\n"
		"Preamp: -1 dB\n");
	FilterEngine engine;
	const auto check = checkLoad(engine, path);
	const auto flow = editorFlow(check);
	harness.require(flow.size() == 3 && check.rejected(1) && check.rejected(2), "the engine refuses both missing files");
	harness.expect(*check.lines.back().channelNames == std::vector<std::wstring>({L"L", L"R"}),
		"the refused lines declare no channels in the engine");
	harness.expect(flow.back().namesInScope == std::vector<std::wstring>({L"L", L"R", L"Wet", L"Echo"}),
		"the Editor declares both targets without checking either the relative or the absolute path");
}

TEST_CASE(CheckLoadTests, testEditorChannelFlowDoesNotWriteToTheLog)
{
	ChannelFlowContext context;
	context.deviceChannels = {L"L", L"R"};
	FILE* stream = nullptr;
	harness.require(tmpfile_s(&stream) == 0 && stream != nullptr, "the log capture is available");
	const std::unique_ptr<FILE, decltype(&std::fclose)> log(stream, std::fclose);
	Logging::useStream(log.get(), true, true, false);
	SCOPE_EXIT {Logging::useStream(stderr, false, false, false);};
	computeChannelFlow({{L"Copy", L"V=1.0e999*R"}, {L"Channel", L"Missing"}}, context);
	harness.expect(std::ftell(log.get()) == 0, "editing a bad Copy factor or unknown channel never writes to the log");
}

TEST_CASE(CheckLoadTests, testRefusalsAreIdentifiedWithoutReadingTheSentence)
{
	const auto path = writeConfig(harness, L"check-refusals.txt",
		"If: nonsense(\nEndIf:\nCopy: R=Absent\nNewChannel: ALL\nStage: nowhere\nChannel:\n");
	FilterEngine engine;
	const auto check = checkLoad(engine, path);
	const auto expect = [&](int line, ConfigRefusal code) {
		harness.expect(std::any_of(check.entries.cbegin(), check.entries.cend(), [&](const auto& entry) {
			return entry.line == line && entry.kind == ConfigLoadTraceEntry::Kind::ParseError
				&& entry.refusal == code && !entry.text.empty();
		}), "typed refusal on line " + std::to_string(line));
	};
	expect(1, ConfigRefusal::ConditionEvaluation);
	expect(3, ConfigRefusal::UnknownCopySource);
	expect(4, ConfigRefusal::InvalidChannelName);
	expect(5, ConfigRefusal::UnknownStage);
	expect(6, ConfigRefusal::Other);
}

TEST_CASE(CheckLoadTests, testVariablesWithoutAValueAreNamedOnce)
{
	const std::wstring path = writeConfig(harness, L"check-variables.txt",
		"Eval: gain = 3\n"
		"If: chanelCount == 2\n"
		"Preamp: `-gain` dB\n"
		"EndIf:\n"
		"If: chanelCount == 6\n"
		"EndIf:\n");
	FilterEngine engine;
	const CheckCollector check = checkLoad(engine, path);

	harness.require(check.line(2) && check.line(3) && check.line(5), "the lines are reported");
	harness.expectTrue(check.line(2)->unsetVariables == std::vector<std::wstring>({L"chanelCount"}),
		"the misspelled variable is named");
	harness.expectTrue(check.line(3)->unsetVariables.empty(), "one that was assigned is not");
	harness.expectTrue(check.line(5)->unsetVariables.empty(), "and the misspelled one is named once");
}
