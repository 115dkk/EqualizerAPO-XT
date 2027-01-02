/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	What loading a configuration reports and resolves: the per-line load
	trace (If/Eval/inline values), parse errors on the line they belong to
	and not on prose, a filter that fails to set up, control-flow and Stage
	mistakes, the Include nesting limit, refused network paths, Include's
	quotes and variables, registry reads through the injected port, and
	analysis mode's frozen Dynamic Velvet.
*/

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mpParser.h>

#include "engine/ConfigLoadTrace.h"
#include "filters/ConfigCommands.h"
#include "platform/windows/Win32Resource.h"
#include "services/logging/Logging.h"
#include "Tests/FakeRegistry.h"
#include "Tests/WavFixtures.h"

#include "EngineOrchestrationTestSupport.h"

namespace
{
class ThrowingSetupFilter : public IFilter
{
public:
	std::vector<std::wstring> initialize(float, unsigned, std::vector<std::wstring>) override
	{
		throw std::runtime_error("the test filter refuses to set up");
	}

	void process(double**, double**, unsigned) override
	{
	}
};

constexpr std::wstring_view throwOnSetup[] = {L"EapoTestThrowOnSetup"};
constexpr std::wstring_view hookedMalformed[] = {L"EapoTestHookedMalformed"};
constexpr std::wstring_view throwWhileParsing[] = {L"EapoTestThrowWhileParsing"};
constexpr std::wstring_view replaceThisFile[] = {L"EapoTestReplaceThisFile"};

// ConfigCommand::read requires a mutable ConfigLine even for a reader that only tests the key.
// cppcheck-suppress constParameterCallback
LineOutcome readThrowOnSetup(ConfigLine& line)
{
	if (line.command != throwOnSetup[0])
		return LineOutcome::notMine();
	return LineOutcome::produced(singleFilter(makeFilter<ThrowingSetupFilter>()));
}

LineOutcome readHookedMalformed(ConfigLine& line)
{
	if (line.command != hookedMalformed[0])
		return LineOutcome::notMine();
	if (line.engine.getParser()->evaluate(L"sampleRate").GetFloat() != line.engine.getSampleRate())
		return LineOutcome::consumed();
	return LineOutcome::malformed(L"onInitialize ran before parsing");
}

// The test reader has the same signature as ConfigCommand::read.
// cppcheck-suppress constParameterCallback
LineOutcome readThrowWhileParsing(ConfigLine& line)
{
	if (line.command != throwWhileParsing[0])
		return LineOutcome::notMine();
	throw std::runtime_error("the test factory refuses to parse");
}

// The Editor commits a save by renaming over the file being parsed.
DWORD replaceError = ERROR_INVALID_FUNCTION;

LineOutcome readReplaceThisFile(ConfigLine& line)
{
	if (line.command != replaceThisFile[0])
		return LineOutcome::notMine();
	const std::wstring saved = line.file + L".saving";
	{
		std::ofstream stream(std::filesystem::path(saved), std::ios::binary | std::ios::trunc);
		stream << "Preamp: -1 dB\n";
	}
	replaceError = MoveFileExW(saved.c_str(), line.file.c_str(), MOVEFILE_REPLACE_EXISTING)
		? ERROR_SUCCESS : GetLastError();
	DeleteFileW(saved.c_str());
	return LineOutcome::consumed();
}

struct TraceCollector : ConfigLoadTraceSink
{
	std::vector<ConfigLoadTraceEntry> entries;
	void addEntry(const ConfigLoadTraceEntry& entry) override
	{
		entries.push_back(entry);
	}
};

std::wstring readLog(FILE* stream)
{
	std::fflush(stream);
	std::rewind(stream);
	std::wstring result;
	wchar_t buffer[1024] = {};
	while (std::fgetws(buffer, static_cast<int>(sizeof(buffer) / sizeof(buffer[0])), stream) != nullptr)
		result.append(buffer);
	return result;
}

void writeUint32(std::ofstream& stream, uint32_t value)
{
	const char bytes[4] = {
		static_cast<char>(value & 0xff),
		static_cast<char>((value >> 8) & 0xff),
		static_cast<char>((value >> 16) & 0xff),
		static_cast<char>((value >> 24) & 0xff)
	};
	stream.write(bytes, sizeof(bytes));
}

std::wstring writeOversizedWavHeader(test::Harness& harness, const std::wstring& fileName)
{
	const std::wstring path = testFilePath(fileName);
	std::ofstream stream(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
	stream.write("RIFF", 4);
	writeUint32(stream, UINT32_MAX);
	stream.write("WAVEfmt ", 8);
	writeUint32(stream, 16);
	const char format[16] = {
		3, 0, 1, 0,                         // IEEE float, mono
		static_cast<char>(0x80), static_cast<char>(0xbb), 0, 0, // 48000 Hz
		0, static_cast<char>(0xdc), 5, 0,   // 48000 * 8 bytes/s
		8, 0, 64, 0
	};
	stream.write(format, sizeof(format));
	stream.write("data", 4);
	writeUint32(stream, UINT32_MAX - 7);
	stream.close();
	harness.require(static_cast<bool>(stream), "the oversized WAV header is written");
	return path;
}

std::wstring writeSparseFile(test::Harness& harness, const std::wstring& fileName,
	uint64_t size)
{
	const std::wstring path = testFilePath(fileName);
	HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	harness.require(file != INVALID_HANDLE_VALUE, "the oversized configuration file opens");
	LARGE_INTEGER end = {};
	end.QuadPart = static_cast<LONGLONG>(size);
	const bool sized = SetFilePointerEx(file, end, nullptr, FILE_BEGIN) != FALSE
		&& SetEndOfFile(file) != FALSE;
	CloseHandle(file);
	harness.require(sized, "the oversized configuration file is sized");
	return path;
}
}

std::span<const ConfigCommand> testConfigCommands()
{
	static const auto commands = [] {
		const auto defaults = config::configCommands();
		std::vector<ConfigCommand> rows(defaults.begin(), defaults.end());
		rows.push_back({throwOnSetup, ConfigGateBoundary::Stage, readThrowOnSetup});
		rows.push_back({hookedMalformed, ConfigGateBoundary::Stage, readHookedMalformed});
		rows.push_back({replaceThisFile, ConfigGateBoundary::Stage, readReplaceThisFile});
		rows.push_back({throwWhileParsing, ConfigGateBoundary::Stage, readThrowWhileParsing});
		return rows;
	}();
	return commands;
}

// The engine reports per-line facts while loading
// (branch decisions, Eval values, swallowed lines) through an attached
// ConfigLoadTraceSink so the Editor can echo them next to the config rows.
// This pins the whole grammar over one representative config: an Eval, a
// taken If with a nested false If inside, a short-circuited ElseIf, a dead
// Else, inline `expression` substitution, and file/line stamping.
TEST_CASE(EngineOrchestrationTests, testConfigLoadTrace)
{
	const std::wstring configPath = writeConfig(harness, L"trace.txt",
		"Eval: x = 2 + 3\n"          // line 1: Eval -> "5"
		"If: x == 5\n"               // line 2: Condition true
		"Preamp: -3 dB\n"            // line 3: executes, no entry
		"If: x > 100\n"              // line 4: Condition false
		"Delay: 1 ms\n"              // line 5: SkippedLine
		"EndIf:\n"                   // line 6: closes nested scope, no entry
		"ElseIf: x == 4\n"           // line 7: chain satisfied -> NotEvaluated
		"Preamp: -1 dB\n"            // line 8: SkippedLine
		"Else:\n"                    // line 9: ElseBranch, inactive
		"Preamp: -2 dB\n"            // line 10: SkippedLine
		"EndIf:\n"                   // line 11: closes outer scope, no entry
		"Preamp: `x - 10` dB\n");    // line 12: InlineValue "-5 dB"

	TraceCollector collector;

	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 512, configPath);

	const std::vector<ConfigLoadTraceEntry>& entries = collector.entries;
	harness.requireEqual((int)entries.size(), 9, "load trace entry count");

	auto expectEntry = [&](int index, int line, ConfigLoadTraceEntry::Kind kind,
		ConfigLoadTraceEntry::Result result, bool active, const std::string& what) {
		const ConfigLoadTraceEntry& entry = entries[(size_t)index];
		harness.expectEqual(entry.line, line, what + ": line");
		harness.expect(entry.kind == kind, what + ": kind");
		harness.expect(entry.result == result, what + ": result");
		harness.expectEqual(entry.active, active, what + ": active");
		harness.expect(entry.file == configPath, what + ": file stamp");
	};

	expectEntry(0, 1, ConfigLoadTraceEntry::Kind::Eval, ConfigLoadTraceEntry::Result::NotEvaluated, false, "Eval");
	harness.expect(collector.entries[0].text == L"5", "Eval reports the computed value");
	harness.expectFalse(collector.entries[0].error, "Eval reports no error");
	expectEntry(1, 2, ConfigLoadTraceEntry::Kind::Condition, ConfigLoadTraceEntry::Result::True, true, "outer If");
	expectEntry(2, 4, ConfigLoadTraceEntry::Kind::Condition, ConfigLoadTraceEntry::Result::False, false, "nested If");
	expectEntry(3, 5, ConfigLoadTraceEntry::Kind::SkippedLine, ConfigLoadTraceEntry::Result::NotEvaluated, false, "swallowed Delay");
	expectEntry(4, 7, ConfigLoadTraceEntry::Kind::Condition, ConfigLoadTraceEntry::Result::NotEvaluated, false, "short-circuited ElseIf");
	expectEntry(5, 8, ConfigLoadTraceEntry::Kind::SkippedLine, ConfigLoadTraceEntry::Result::NotEvaluated, false, "swallowed Preamp");
	expectEntry(6, 9, ConfigLoadTraceEntry::Kind::ElseBranch, ConfigLoadTraceEntry::Result::NotEvaluated, false, "dead Else");
	expectEntry(7, 10, ConfigLoadTraceEntry::Kind::SkippedLine, ConfigLoadTraceEntry::Result::NotEvaluated, false, "swallowed Preamp inside the dead Else");
	expectEntry(8, 12, ConfigLoadTraceEntry::Kind::InlineValue, ConfigLoadTraceEntry::Result::NotEvaluated, false, "inline value");
	// The engine trims only the command key, not the parameter text, so the
	// substituted string keeps the space after the colon - the entry reports
	// exactly what the downstream readers saw.
	harness.expect(collector.entries[8].text == L" -5 dB", "inline substitution reports the resolved parameters");

	// Consume the initial publication before asking the single-slot channel to
	// publish another configuration.
	processDcBlock(engine, 0.0f, 0.0f, 512);
	// A second load without a sink must not crash and must add nothing.
	engine.setLoadTraceSink(nullptr);
	engine.loadConfig(configPath);
	harness.expectEqual((int)collector.entries.size(), (int)entries.size(),
		"detached sink receives nothing on a reload");
}

// Audit #467 TD-45: the load session, rather than three readers, owns the
// Device/If/Stage gates. Every executable line hidden by one gate is traced.
TEST_CASE(EngineOrchestrationTests, testNestedDeviceAndIfGatesTraceEverySkippedLine)
{
	const std::wstring configPath = writeConfig(harness, L"nested-device-if-gates.txt",
		"If: 1\n"                         // line 1: open If
		"Device: never-matches\n"         // line 2: close Device inside If
		"Preamp: -40 dB\n"                // line 3: skipped by Device
		"Device: all\n"                   // line 4: reopen Device
		"EndIf:\n"                        // line 5: close If
		"Device: never-matches\n"         // line 6: close Device
		"If: 1\n"                         // line 7: skipped inside Device
		"Preamp: -40 dB\n"                // line 8: skipped inside Device
		"Device: all\n"                   // line 9: reopen Device
		"Preamp: -6.0206 dB\n");          // line 10: executes
	TraceCollector collector;
	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	std::vector<int> skippedLines;
	std::vector<int> conditionLines;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::SkippedLine)
			skippedLines.push_back(entry.line);
		if (entry.kind == ConfigLoadTraceEntry::Kind::Condition)
			conditionLines.push_back(entry.line);
	}
	harness.requireEqual(skippedLines.size(), size_t(3),
		"Device and If nesting reports each skipped executable line");
	harness.expectEqual(skippedLines[0], 3, "Device inside If skips its Preamp line");
	harness.expectEqual(skippedLines[1], 7, "If inside a closed Device is itself skipped");
	harness.expectEqual(skippedLines[2], 8, "the body inside the closed Device is skipped");
	harness.requireEqual(conditionLines.size(), size_t(1),
		"the If hidden by Device was not evaluated");
	harness.expectEqual(conditionLines[0], 1, "only the open Device's If is evaluated");

	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(output[(size_t)478 * 2], 0.5f, 1e-3f,
		"only the Preamp below the reopened Device runs");
}

// An included file gets the caller's gate state, but changes it makes do not
// leak back. Device's historical end-of-file reset had this exact result.
TEST_CASE(EngineOrchestrationTests, testIncludedStageAndDeviceGatesAreRestoredAndTraced)
{
	const std::wstring stagePath = writeConfig(harness, L"included-stage-gate.txt",
		"Stage: pre-mix\n"
		"Preamp: -40 dB\n");
	const std::wstring devicePath = writeConfig(harness, L"included-device-gate.txt",
		"Device: never-matches\n"
		"Preamp: -40 dB\n");
	const std::wstring configPath = writeConfig(harness, L"included-gates.txt",
		"Include: included-stage-gate.txt\n"
		"Include: included-device-gate.txt\n"
		"Preamp: -6.0206 dB\n");
	TraceCollector collector;
	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	bool stageSkipped = false;
	bool deviceSkipped = false;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind != ConfigLoadTraceEntry::Kind::SkippedLine || entry.line != 2)
			continue;
		stageSkipped = stageSkipped || entry.file == stagePath;
		deviceSkipped = deviceSkipped || entry.file == devicePath;
	}
	harness.expect(stageSkipped, "a line under Stage in an Include is traced as skipped");
	harness.expect(deviceSkipped, "a line under Device in an Include is traced as skipped");

	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(output[(size_t)478 * 2], 0.5f, 1e-3f,
		"Device and Stage changes inside included files do not affect the outer file");
}

TEST_CASE(EngineOrchestrationTests, testUnclosedIfInIncludeIsReportedAndDoesNotLeak)
{
	const std::wstring includedPath = writeConfig(harness, L"included-unclosed-if.txt",
		"If: 1\n"
		"Preamp: -6.0206 dB\n");
	const std::wstring configPath = writeConfig(harness, L"include-unclosed-if.txt",
		"Include: included-unclosed-if.txt\n"
		"Preamp: -6.0206 dB\n");
	TraceCollector collector;
	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	const ConfigLoadTraceEntry* unclosed = nullptr;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError
			&& entry.text.find(L"no EndIf") != std::wstring::npos)
		{
			unclosed = &entry;
		}
	}
	harness.require(unclosed != nullptr, "an If left open in an included file is reported");
	harness.expect(unclosed->file == includedPath, "the unclosed If report names its included file");
	harness.expectEqual(unclosed->line, 1, "the unclosed If report stays on its opening line");

	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(output[(size_t)478 * 2], 0.25f, 1e-3f,
		"the included If is restored before the outer file continues");
}

TEST_CASE(EngineOrchestrationTests, testFailedLoadLeavesTheNextLoadWithOpenGates)
{
	const std::wstring initial = writeConfig(harness, L"gate-rollback-initial.txt", "# empty\n");
	const std::wstring failing = writeConfig(harness, L"gate-rollback-failing.txt",
		"If: 1\n"
		"EapoTestThrowOnSetup: now\n");
	const std::wstring next = writeConfig(harness, L"gate-rollback-next.txt",
		"Preamp: -6.0206 dB\n");
	FilterEngine engine(testConfigCommands());
	initializeEngine(engine, 48000, 2, 480, initial);
	processDcBlock(engine, 0.0f, 0.0f, 480);

	harness.expectFalse(engine.loadConfig(failing),
		"a later filter setup failure rolls back the load with an open If");
	harness.expect(engine.loadConfig(next), "the configuration after the failure loads");
	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(output[(size_t)478 * 2], 0.5f, 1e-3f,
		"the next load starts with every gate open");
}

// Audit #467 TD-08: every condition-evaluation failure makes that condition
// false and malformed, so its body is skipped and its EndIf still closes it.
TEST_CASE(EngineOrchestrationTests, testBadRegexIfSkipsItsBodyAndKeepsItsEndIf)
{
	const std::wstring configPath = writeConfig(harness, L"bad-regex-if.txt",
		"If: regexSearch(\"[\", \"abc\") != \"\"\n"
		"Preamp: -40 dB\n"
		"EndIf:\n");
	TraceCollector collector;
	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	std::vector<const ConfigLoadTraceEntry*> errors;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			errors.push_back(&entry);
	}
	harness.requireEqual(errors.size(), size_t(1),
		"an If with a bad regular expression reports exactly one parse error");
	harness.expectEqual(errors[0]->line, 1, "the parse error is attached to the If line");
	harness.expect(errors[0]->text.find(L"EndIf without an If") == std::wstring::npos,
		"the matching EndIf was incorrectly reported as orphaned");

	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(output[(size_t)478 * 2], 1.0f, 1e-6f,
		"the body of an If whose condition failed to evaluate was applied");
}

TEST_CASE(EngineOrchestrationTests, testLegacySemicolonMappingsApplyStereoFir)
{
	testSubdirectory(L"legacy-secs");
	const std::wstring filterDirectory = testSubdirectory(L"legacy-secs\\filters");
	const std::vector<std::vector<double>> taps = {{0.5, -0.25, 0.125}, {0.25, 0.125, -0.0625}};
	for (size_t channel = 0; channel < taps.size(); ++channel)
	{
		const std::wstring path = filterDirectory + (channel == 0 ? L"\\left.wav" : L"\\right.wav");
		trackWrittenFile(path);
		harness.require(test::writeWavFile(path, 48000, taps[channel]), "write the stereo FIR fixtures");
	}
	writeConfig(harness, L"legacy-secs\\filters\\filters.txt",
		"Channel: VML\nConvolution: left.wav\n"
		"Channel: VMR\nConvolution: right.wav\n");
	const std::wstring configPath = writeConfig(harness, L"legacy-secs\\config.txt",
		"Eval: inL=1;inR=2\nEval: outL=1;outR=2\n"
		"Copy: VML=0.0 VMR=0.0\n"
		"If: inL >= 1 && inL <= inputChannelCount\nCopy: VML=`inL`\nEndIf:\n"
		"If: inR >= 1 && inR <= inputChannelCount\nCopy: VMR=`inR`\nEndIf:\n"
		"Include: filters\\filters.txt\n"
		"Copy: `inL`=0.0 `inR`=0.0\n"
		"If: outL >= 1 && outL <= outputChannelCount\nCopy: `outL`=VML\nEndIf:\n"
		"If: outR >= 1 && outR <= outputChannelCount\nCopy: `outR`=VMR\nEndIf:\n"
		"Channel: all\n");

	TraceCollector collector;
	test::FakeRegistry registry;
	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	EngineSetup setup = testEngineSetup(48000, 2, 2, 128, configPath);
	setup.registry = &registry;
	engine.initialize(setup);
	for (const ConfigLoadTraceEntry& entry : collector.entries)
		harness.expectFalse(entry.error, "legacy stereo FIR configuration has no load error");

	constexpr unsigned frames = 1024;
	const unsigned arrivals[] = {256, 640};
	std::vector<double> input(frames * 2, 0.0);
	std::vector<double> output(frames * 2, 0.0);
	for (size_t channel = 0; channel < taps.size(); ++channel)
		input[arrivals[channel] * 2 + channel] = 1.0;
	for (unsigned offset = 0; offset < frames; offset += 128)
		engine.process(output.data() + offset * 2, input.data() + offset * 2, 128);

	double maxError = 0.0;
	bool allFinite = true;
	for (unsigned frame = 0; frame < frames; ++frame)
	{
		for (size_t channel = 0; channel < taps.size(); ++channel)
		{
			const bool inResponse = frame >= arrivals[channel] && frame - arrivals[channel] < taps[channel].size();
			const double expected = inResponse ? taps[channel][frame - arrivals[channel]] : 0.0;
			allFinite = allFinite && std::isfinite(output[frame * 2 + channel]);
			const double error = std::abs(output[frame * 2 + channel] - expected);
			if (error > maxError)
				maxError = error;
		}
	}
	harness.expectTrue(allFinite, "every stereo FIR output sample is finite");
	harness.expectNear(maxError, 0.0, 1e-8,
		"every stereo output sample follows its own FIR without bypass or channel leakage");
}

// The parse-error channel that replaced the engine's guess. What matters is the
// pair of judgements: a reader's own broken line is reported, and a line no
// reader claimed is not - because prose and notes are how 1.4.2 configurations
// carry comments, and reporting those would bury the real diagnostics.
TEST_CASE(EngineOrchestrationTests, testParseErrorsAreReportedPerLineAndProseIsNot)
{
	const std::wstring configPath = writeConfig(harness, L"parse-errors.txt",
		"Convolution:\n"                    // line 1: its own command, no path
		"Channel:\n"                        // line 2: its own command, no channel
		"Copy:\n"                           // line 3: its own command, no assignment
		"GraphicEQ:\n"                      // line 4: its own command, no nodes
		// The pre-S7 commands joined the reporting generation in audit #275
		// (TD-03); the four lines below used to fail in silence or log-only.
		"Filter 1: ON PK Fc 1000 Hz\n"      // line 5: peaking without gain or Q
		"Filter 2: ON IIR Order 2\n"        // line 6: IIR without coefficients (one report, not a BiQuad echo)
		"Delay: quickly\n"                  // line 7: delay without a parsable amount
		"Preamp: loud\n"                    // line 8: preamp without a parsable gain
		"remember to try 2 dB less here\n"  // line 9: prose, not an error
		"copy: a note to self\n"            // line 10: wrong case, so prose
		"Filter 3: OFF PK Fc 99999999 Hz\n" // line 11: disabled, so a no-op rather than an error
		"Preamp: -3 dB\n");                 // line 12: fine, and must still run

	TraceCollector collector;

	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 512, configPath);

	std::vector<int> errorLines;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind != ConfigLoadTraceEntry::Kind::ParseError)
			continue;
		harness.expect(entry.error, "a parse error is flagged as one");
		harness.expect(!entry.text.empty(), "the reader gives a reason");
		harness.expect(entry.file == configPath, "stamped with the file it is in");
		errorLines.push_back(entry.line);
	}

	harness.requireEqual(errorLines.size(), size_t(8),
		"one report per broken line, none for the prose lines, none for the disabled filter, "
		"and no BiQuad echo of the broken IIR line");
	for (int line = 0; line < 8; line++)
		harness.expectEqual(errorLines[(size_t)line], line + 1,
			"the reports land on the lines that are broken, in order");

	// The load kept going: half a configuration is still worth running, and a
	// broken line must not take the working ones below it with it. loadConfig
	// answers false only when the whole load failed.
	processDcBlock(engine, 0.0f, 0.0f, 512);
	harness.expect(engine.loadConfig(configPath),
		"a configuration with eight unusable lines still loads, because the working lines below them have to run");
}

TEST_CASE(EngineOrchestrationTests, testReaderExceptionReportsAnErrorOnItsConfigLine)
{
	const std::wstring configPath = writeConfig(harness, L"throwing-factory.txt",
		"EapoTestThrowWhileParsing: now\n"
		"Preamp: -6.0206 dB\n");
	TraceCollector collector;
	FilterEngine engine(testConfigCommands());
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	const ConfigLoadTraceEntry* error = nullptr;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			error = &entry;
	}
	harness.require(error != nullptr, "a reader exception is reported on the load trace");
	harness.expectEqual(error->line, 1, "the reader exception is attached to its line");
	harness.expect(error->file == configPath, "the reader exception names its configuration file");
	harness.expect(error->error, "the reader exception is flagged as an error");
	harness.expect(error->text.find(L"the test factory refuses to parse") != std::wstring::npos,
		"the reader exception carries its reason");
}

TEST_CASE(EngineOrchestrationTests, testUnusableImpulseResponsesReportReasonsOnTheirConfigLines)
{
	const std::wstring mismatchName = L"ir-rate-mismatch.wav";
	const std::wstring mismatchPath = testDirectory() + L"\\" + mismatchName;
	trackWrittenFile(mismatchPath);
	harness.require(test::writeWavFile(mismatchPath, 44101, std::vector<double>{1.0}),
		"the sample-rate mismatch WAV is written");
	const std::wstring emptyName = L"ir-empty.wav";
	const std::wstring emptyPath = testDirectory() + L"\\" + emptyName;
	trackWrittenFile(emptyPath);
	harness.require(test::writeWavFile(emptyPath, 48000, std::vector<double>{}),
		"the empty WAV is written");
	const std::wstring configPath = writeConfig(harness, L"unusable-ir-lines.txt",
		"Convolution: ir-rate-mismatch.wav\n"
		"MultiConvolution: L=0 ir-empty.wav\n");
	TraceCollector collector;
	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	std::vector<const ConfigLoadTraceEntry*> errors;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			errors.push_back(&entry);
	}
	harness.requireEqual(errors.size(), size_t(2),
		"each unusable impulse response reports one load-trace error");
	harness.expectEqual(errors[0]->line, 1, "the sample-rate mismatch is attached to its line");
	harness.expect(errors[0]->file == configPath, "the sample-rate mismatch names its configuration file");
	harness.expect(errors[0]->error, "the sample-rate mismatch is flagged as an error");
	harness.expect(errors[0]->text.find(L"44101") != std::wstring::npos
		&& errors[0]->text.find(L"48000") != std::wstring::npos,
		"the sample-rate mismatch names both rates");
	harness.expectEqual(errors[1]->line, 2, "the empty impulse response is attached to its line");
	harness.expect(errors[1]->error, "the empty impulse response is flagged as an error");
	harness.expect(errors[1]->text.find(L"no usable audio") != std::wstring::npos,
		"the empty impulse response carries its reason");
}

// Audit #467 TD-11: load-time gains that cannot become finite linear values
// are malformed, while a runtime IIR overflow silences that block and resets
// its state so the next block can recover.
TEST_CASE(EngineOrchestrationTests, testNonFiniteFilterOutputIsRejectedOrRecovered)
{
	auto parseErrors = [](const TraceCollector& collector) {
		std::vector<const ConfigLoadTraceEntry*> result;
		for (const ConfigLoadTraceEntry& entry : collector.entries)
		{
			if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
				result.push_back(&entry);
		}
		return result;
	};
	auto allFinite = [](const std::vector<float>& samples) {
		return std::all_of(samples.begin(), samples.end(), [](float sample) {
			return std::isfinite(sample);
		});
	};

	const std::wstring preampPath = writeConfig(harness, L"nonfinite-preamp.txt",
		"Preamp: 99999 dB\n");
	TraceCollector preampTrace;
	FilterEngine preamp;
	preamp.setLoadTraceSink(&preampTrace);
	initializeEngine(preamp, 48000, 2, 2048, preampPath);
	const std::vector<float> preampOutput = processDcBlock(preamp, 1.0f, 1.0f, 2048);
	const std::vector<const ConfigLoadTraceEntry*> preampErrors = parseErrors(preampTrace);
	harness.requireEqual(preampErrors.size(), size_t(1),
		"Preamp outside the accepted dB range reports exactly one parse error");
	harness.expectEqual(preampErrors[0]->line, 1, "the Preamp parse error is attached to its line");
	harness.expect(allFinite(preampOutput), "Preamp 99999 dB emitted non-finite samples");
	harness.expectNear(preampOutput[0], 1.0f, 1e-6f,
		"a rejected non-finite Preamp changed the signal");

	const std::wstring graphicEqPath = writeConfig(harness, L"out-of-range-graphic-eq.txt",
		"GraphicEQ: 100 6000; 1000 0\n");
	TraceCollector graphicEqTrace;
	FilterEngine graphicEq;
	graphicEq.setLoadTraceSink(&graphicEqTrace);
	initializeEngine(graphicEq, 48000, 2, 2048, graphicEqPath);
	const std::vector<float> graphicEqOutput = processDcBlock(graphicEq, 1.0f, 1.0f, 2048);
	const std::vector<const ConfigLoadTraceEntry*> graphicEqErrors = parseErrors(graphicEqTrace);
	harness.requireEqual(graphicEqErrors.size(), size_t(1),
		"a GraphicEQ gain outside the accepted dB range reports exactly one parse error");
	harness.expectEqual(graphicEqErrors[0]->line, 1,
		"the GraphicEQ parse error is attached to its line");
	harness.expect(graphicEqErrors[0]->text.find(L"6000") != std::wstring::npos
		&& graphicEqErrors[0]->text.find(L"-200 to 200") != std::wstring::npos,
		"the GraphicEQ parse error names the value and accepted range");
	harness.expect(allFinite(graphicEqOutput), "GraphicEQ with an unbounded gain emitted non-finite samples");
	harness.expectNear(graphicEqOutput[0], 1.0f, 1e-6f,
		"a rejected non-finite GraphicEQ changed the signal");
}

TEST_CASE(EngineOrchestrationTests, testUnstableIirBlockStaysFiniteAndRecovers)
{
	auto allFinite = [](const std::vector<float>& samples) {
		return std::all_of(samples.begin(), samples.end(), [](float sample) {
			return std::isfinite(sample);
		});
	};
	const std::wstring iirPath = writeConfig(harness, L"nonfinite-iir.txt",
		"Filter: ON IIR Order 1 Coefficients 1 0 1 -2\n");
	FilterEngine iir;
	initializeEngine(iir, 48000, 2, 480, iirPath);
	const std::vector<float> overflowingBlock = processDcBlock(iir, 1.0f, 1.0f, 480);
	harness.expect(allFinite(overflowingBlock), "an unstable IIR emitted non-finite samples");
	harness.expect(std::all_of(overflowingBlock.begin(), overflowingBlock.end(), [](float sample) {
		return sample == 0.0f;
	}), "the IIR block that overflowed was not replaced with silence");

	const std::vector<float> recoveredBlock = processDcBlock(iir, 0.0f, 0.0f, 16);
	harness.expect(allFinite(recoveredBlock), "the IIR kept non-finite state after its overflow reset");
	harness.expect(std::all_of(recoveredBlock.begin(), recoveredBlock.end(), [](float sample) {
		return sample == 0.0f;
	}), "the IIR did not recover to finite silence on the next block");
}

// Notepad's "UTF-8 with BOM" puts EF BB BF before the first command. The
// command must run, not fall through as an unclaimed line.
TEST_CASE(EngineOrchestrationTests, testByteOrderMarkDoesNotHideTheFirstCommand)
{
	const std::wstring configPath = writeConfig(harness, L"byte-order-mark.txt",
		"\xEF\xBB\xBFPreamp: -6.0206 dB\r\n");

	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, configPath);
	const std::vector<float> out = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(out[0], 0.5f, 1e-3f, "the first command after a byte order mark applies");
}

TEST_CASE(EngineOrchestrationTests, testReaderSeesInitializedConstantsAndReportsParseErrors)
{
	const std::wstring configPath = writeConfig(harness, L"hooked-malformed.txt",
		"EapoTestHookedMalformed: bad\n");
	TraceCollector collector;
	FilterEngine engine(testConfigCommands());
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 512, configPath);

	harness.requireEqual(collector.entries.size(), size_t(1),
		"the reader reports its malformed line once");
	harness.expect(collector.entries[0].kind == ConfigLoadTraceEntry::Kind::ParseError,
		"the outcome becomes a parse error");
	harness.expect(collector.entries[0].text == L"onInitialize ran before parsing",
		"the engine defined the sample rate before reading the line");
	harness.expectEqual(collector.entries[0].line, 1,
		"the error is stamped on its line");
}

// Audit #348 TD-18: a filter that throws while being set up rolls the whole
// load back, as before, and now names the line it came from.
TEST_CASE(EngineOrchestrationTests, testFilterSetupFailureNamesItsLine)
{
	const std::wstring good = writeConfig(harness, L"setup-good.txt", "Preamp: -6.0206 dB\n");
	const std::wstring bad = writeConfig(harness, L"setup-bad.txt",
		"Preamp: -20 dB\n"               // line 1: fine
		"EapoTestThrowOnSetup: now\n");  // line 2: its filter throws in initialize

	FilterEngine engine(testConfigCommands());
	initializeEngine(engine, 48000, 2, 480, good);
	processDcBlock(engine, 0.0f, 0.0f, 480);
	TraceCollector collector;
	engine.setLoadTraceSink(&collector);

	harness.expectFalse(engine.loadConfig(bad), "a load whose filter cannot be set up fails as a whole");
	const ConfigLoadTraceEntry* setup = nullptr;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::SetupError)
			setup = &entry;
	}
	harness.require(setup != nullptr, "the failure is on the load trace");
	harness.expectEqual(setup->line, 2, "on the line whose filter threw");
	harness.expect(setup->file == bad, "in the file it is in");
	harness.expect(setup->error, "flagged as an error");
	harness.expect(setup->text.find(L"the test filter refuses to set up") != std::wstring::npos,
		"carrying the reason the filter gave");

	const std::vector<float> after = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(after[0], 0.5f, 1e-3f, "and the previous configuration keeps running");
}

TEST_CASE(EngineOrchestrationTests, testFilterSetupFailureInsideAnIncludedFileRollsBackTheWholeLoad)
{
	const std::wstring good = writeConfig(harness, L"setup-include-good.txt", "Preamp: -6.0206 dB\n");
	const std::wstring included = writeConfig(harness, L"setup-include-bad-inner.txt",
		"Preamp: -20 dB\n"
		"EapoTestThrowOnSetup: now\n");
	const std::wstring bad = writeConfig(harness, L"setup-include-bad-root.txt",
		"Include: setup-include-bad-inner.txt\n"
		"Preamp: -20 dB\n");

	FilterEngine engine(testConfigCommands());
	initializeEngine(engine, 48000, 2, 480, good);
	processDcBlock(engine, 0.0f, 0.0f, 480);
	TraceCollector collector;
	engine.setLoadTraceSink(&collector);

	harness.expectFalse(engine.loadConfig(bad),
		"a filter setup failure inside an included file fails the whole load");
	const ConfigLoadTraceEntry* setup = nullptr;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::SetupError)
			setup = &entry;
	}
	harness.require(setup != nullptr, "the included filter failure is on the load trace");
	harness.expectEqual(setup->line, 2, "the included filter failure names its line");
	harness.expect(setup->file == included, "the included filter failure names its file");
	harness.expect(setup->error, "the included filter failure is flagged as an error");

	const std::vector<float> after = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(after[(size_t)478 * 2], 0.5f, 1e-3f,
		"the configuration before the failed include keeps running");
}

TEST_CASE(EngineOrchestrationTests, testAnOversizedRootKeepsTheRunningConfigurationAndLogsTheLimit)
{
	const std::wstring path = writeConfig(harness, L"root-size.txt", "Preamp: -6.0206 dB\n");
	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, path);
	processDcBlock(engine, 0.0f, 0.0f, 480);
	writeSparseFile(harness, L"root-size.txt", 16777217);

	FILE* logFile = nullptr;
	harness.require(tmpfile_s(&logFile) == 0 && logFile != nullptr, "the size refusal log capture is available");
	Logging::useStream(logFile, false, true, false);
	const bool loaded = engine.loadConfig(path);
	const std::wstring log = readLog(logFile);
	Logging::useStream(stderr, false, false, false);
	std::fclose(logFile);

	harness.expectFalse(loaded, "a root file over 16 MiB fails the load");
	harness.expect(log.find(L"16777217 bytes; the limit is 16777216 bytes") != std::wstring::npos,
		"the size refusal names both the file size and the limit");
	const auto after = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(after.back(), 0.5f, 1e-3f, "an oversized root keeps the running preamp");
}

// A byte range lock is how this test makes a read fail after the open
// succeeded; the Linux and Android builds of this file have no such lock.
#ifdef _WIN32
TEST_CASE(EngineOrchestrationTests, testAReadFailureAfterOpeningTheRootKeepsTheRunningConfiguration)
{
	const std::wstring path = writeConfig(harness, L"root-read.txt", "Preamp: -6.0206 dB\n");
	FilterEngine engine;
	initializeEngine(engine, 48000, 2, 480, path);
	processDcBlock(engine, 0.0f, 0.0f, 480);
	winutil::UniqueHandle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
	harness.require(static_cast<bool>(file), "the root permits another reader to open it");
	OVERLAPPED firstByte = {};
	harness.require(LockFileEx(file.get(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
		0, 1, 0, &firstByte) != FALSE, "a byte range lock prevents reading the first byte");

	harness.expectFalse(engine.loadConfig(path), "a root read failure after open fails the load");
	const auto after = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(after.back(), 0.5f, 1e-3f, "an unreadable root keeps the running preamp");
}

TEST_CASE(EngineOrchestrationTests, testAnIncludedFileReadFailureIsReportedOnTheIncludeLine)
{
	const auto child = writeConfig(harness, L"locked-child.txt", "Preamp: -20 dB\n");
	const auto parent = writeConfig(harness, L"include-locked.txt",
		"# parent\nInclude: locked-child.txt\nPreamp: -6.0206 dB\n");
	winutil::UniqueHandle file(CreateFileW(child.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
	OVERLAPPED firstByte = {};
	harness.require(file && LockFileEx(file.get(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
		0, 1, 0, &firstByte), "the child can be opened but not read");
	TraceCollector trace;
	FilterEngine engine;
	engine.setLoadTraceSink(&trace);
	initializeEngine(engine, 48000, 2, 480, parent);
	harness.expectNear(processDcBlock(engine, 1.0f, 1.0f, 480).back(), 0.5f, 1e-3f,
		"the preamp after the failed Include still runs");
	harness.expect(std::any_of(trace.entries.begin(), trace.entries.end(), [](const ConfigLoadTraceEntry& entry) {
		return entry.kind == ConfigLoadTraceEntry::Kind::ParseError && entry.line == 2
			&& entry.text.find(L"locked-child.txt") != std::wstring::npos
			&& entry.text.find(L"read") != std::wstring::npos;
	}), "the Include line reports the child file and the read failure");
}
#endif

TEST_CASE(EngineOrchestrationTests, testFailedLoadLogNamesTheIncludedSetupFailurePosition)
{
	const std::wstring good = writeConfig(harness, L"setup-log-good.txt", "Preamp: -6.0206 dB\n");
	const std::wstring included = writeConfig(harness, L"setup-log-bad-inner.txt",
		"Preamp: -20 dB\n"
		"EapoTestThrowOnSetup: now\n");
	const std::wstring bad = writeConfig(harness, L"setup-log-bad-root.txt",
		"Include: setup-log-bad-inner.txt\n");
	FilterEngine engine(testConfigCommands());
	initializeEngine(engine, 48000, 2, 480, good);
	processDcBlock(engine, 0.0f, 0.0f, 480);

	FILE* logFile = nullptr;
	harness.require(tmpfile_s(&logFile) == 0 && logFile != nullptr,
		"the failed-load log capture is available");
	Logging::useStream(logFile, false, true, false);
	const bool loaded = engine.loadConfig(bad);
	const std::wstring log = readLog(logFile);
	Logging::useStream(stderr, false, false, false);
	std::fclose(logFile);

	harness.expectFalse(loaded, "the setup failure used for the log check fails the load");
	const std::wstring position = L"(line 2 of " + included + L")";
	harness.expect(log.find(position) != std::wstring::npos,
		"the failed-load log names the included file and line");
}

// Audit #348 TD-18: these reached only the log; now they are on the line.
TEST_CASE(EngineOrchestrationTests, testControlFlowAndStageMistakesAreReported)
{
	const std::wstring configPath = writeConfig(harness, L"control-mistakes.txt",
		"Stage: pre-mix premix\n"  // line 1: one unknown stage among known ones
		"ElseIf: 1\n"              // line 2: no If before it
		"Else:\n"                  // line 3: no If before it
		"EndIf:\n"                 // line 4: no If before it
		"If: 1\n"                  // line 5: never closed
		"Preamp: -3 dB\n");        // line 6

	FilterEngine engine;
	TraceCollector collector;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	std::vector<int> lines;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			lines.push_back(entry.line);
	}
	harness.requireEqual(lines.size(), size_t(5), "an unknown stage, three strays and the unclosed If");
	harness.expectEqual(lines[0], 1, "the unknown stage on its line");
	harness.expectEqual(lines[1], 2, "the stray ElseIf on its line");
	harness.expectEqual(lines[2], 3, "the stray Else on its line");
	harness.expectEqual(lines[3], 4, "the stray EndIf on its line");
	harness.expectEqual(lines[4], 5, "the unclosed If on its own line, where the Editor has a row for it");
}

TEST_CASE(EngineOrchestrationTests, testIncludeRecursionLimitIsReported)
{
	const std::wstring configPath = writeConfig(harness, L"self-include.txt", "Include: self-include.txt\n");

	FilterEngine engine;
	TraceCollector collector;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);

	size_t reports = 0;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError && entry.text.find(L"nested") != std::wstring::npos)
			reports++;
	}
	harness.expectEqual(reports, size_t(1), "the include that hits the nesting limit is reported once");
}

TEST_CASE(EngineOrchestrationTests, testConfigReferencedRemotePathsAreRefused)
{
	writeConfig(harness, L"local-included.txt", "Preamp: -1 dB\n");
	const std::wstring configPath = writeConfig(harness, L"remote-paths.txt",
		"Include: \\\\eapo-policy-test.invalid\\share\\nested.txt\n"
		"Convolution: \\\\eapo-policy-test.invalid\\share\\ir.wav\n"
		"MultiConvolution: L=0 \\\\eapo-policy-test.invalid\\share\\ir.wav\n"
		"SubwooferRouting: Profile \\\\eapo-policy-test.invalid\\share\\p.swxt.json\n"
		"VSTPlugin: Library \\\\eapo-policy-test.invalid\\share\\plugin.dll\n"
		"Include: local-included.txt\n"
		"Preamp: -3 dB\n");

	TraceCollector collector;

	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 512, configPath);

	std::vector<const ConfigLoadTraceEntry*> errors;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			errors.push_back(&entry);
	}

#ifdef _WIN32
	harness.requireEqual(errors.size(), size_t(5),
		"the five remote references are refused and the local lines still load");
	for (size_t index = 0; index < errors.size(); ++index)
	{
		const ConfigLoadTraceEntry& entry = *errors[index];
		harness.expectEqual(entry.line, static_cast<int>(index + 1),
			"remote path errors are reported on lines 1 through 5 in order");
		harness.expect(entry.error, "a remote path refusal is flagged as an error");
		harness.expect(entry.file == configPath, "a remote path refusal names its configuration file");
		harness.expect(entry.text.find(L"network share") != std::wstring::npos,
			"a remote path refusal identifies the network-share policy");
	}
#else
	// Android has no remote-drive policy: these spellings are local absolute
	// names. Four file-backed commands report the missing files; the VST stub
	// parses its line and supplies a pass-through filter without loading a module.
	harness.requireEqual(errors.size(), size_t(4),
		"the four missing local files are reported and the VST stub still loads");
	for (size_t index = 0; index < errors.size(); ++index)
	{
		const ConfigLoadTraceEntry& entry = *errors[index];
		harness.expectEqual(entry.line, static_cast<int>(index + 1),
			"local file errors are reported on lines 1 through 4 in order");
		harness.expect(entry.error, "a missing local file is flagged as an error");
		harness.expect(entry.file == configPath, "a missing local file names its configuration file");
		harness.expect(entry.text.find(L"errno") != std::wstring::npos,
			"a missing local file names the POSIX error");
	}
#endif

	processDcBlock(engine, 0.0f, 0.0f, 512);
	harness.expect(engine.loadConfig(configPath),
		"a configuration with refused remote references and working local lines still loads");
}

// Audit #467 TD-06/TD-07: a local name that resolves but cannot be opened is
// malformed on its own line. The rest of the configuration still runs.
TEST_CASE(EngineOrchestrationTests, testMissingReferencedFilesAreReportedAndLoadingContinues)
{
	struct MissingReferenceCase
	{
		const wchar_t* configName;
		const wchar_t* missingName;
		const char* line;
	};
	const MissingReferenceCase cases[] = {
		{L"missing-convolution.txt", L"missing-convolution.wav",
			"Convolution: missing-convolution.wav\nPreamp: -6.0206 dB\n"},
		{L"missing-multiconvolution.txt", L"missing-multiconvolution.wav",
			"MultiConvolution: L=0 missing-multiconvolution.wav\nPreamp: -6.0206 dB\n"},
		{L"missing-include.txt", L"missing-included.txt",
			"Include: missing-included.txt\nPreamp: -6.0206 dB\n"}
	};

	for (const MissingReferenceCase& item : cases)
	{
		const std::wstring configPath = writeConfig(harness, item.configName, item.line);
		TraceCollector collector;
		FilterEngine engine;
		engine.setLoadTraceSink(&collector);
		initializeEngine(engine, 48000, 2, 480, configPath);

		std::vector<const ConfigLoadTraceEntry*> errors;
		for (const ConfigLoadTraceEntry& entry : collector.entries)
		{
			if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
				errors.push_back(&entry);
		}
		harness.expectEqual(errors.size(), size_t(1),
			"a missing referenced file reports exactly one parse error");
		if (errors.size() == 1)
		{
			harness.expectEqual(errors[0]->line, 1,
				"the missing-file error is attached to its reference line");
			harness.expect(errors[0]->text.find(item.missingName) != std::wstring::npos,
				"the missing-file error names the referenced file");
#ifdef _WIN32
			harness.expect(errors[0]->text.find(L"(error 2)") != std::wstring::npos,
				"the missing-file error includes the Win32 code");
#else
			harness.expect(errors[0]->text.find(L"No such file or directory") != std::wstring::npos
				&& errors[0]->text.find(L"(errno 2)") != std::wstring::npos,
				"the missing-file error includes the POSIX reason and errno");
#endif
		}

		const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 480);
		harness.expectNear(output[(size_t)478 * 2], 0.5f, 1e-3f,
			"a line after the missing reference did not load and run");
	}
}

// Audit #467 TD-57: dimensions and file sizes are refused before either
// reader reserves memory for the contents, and the owning config line gets the
// file name and declared size in its parse error.
TEST_CASE(EngineOrchestrationTests, testOversizedImpulseAndConfigurationAreMalformed)
{
	const std::wstring wavName = L"oversized-header.wav";
	writeOversizedWavHeader(harness, wavName);
	const std::wstring irConfig = writeConfig(harness, L"oversized-ir-config.txt",
		"Convolution: oversized-header.wav\n"
		"Preamp: -6.0206 dB\n");
	TraceCollector irTrace;
	FilterEngine irEngine;
	irEngine.setLoadTraceSink(&irTrace);
	initializeEngine(irEngine, 48000, 2, 480, irConfig);

	const ConfigLoadTraceEntry* irError = nullptr;
	for (const ConfigLoadTraceEntry& entry : irTrace.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			irError = &entry;
	}
	harness.require(irError != nullptr,
		"an impulse response whose header claims too many samples is malformed");
	harness.expectEqual(irError->line, 1, "the oversized impulse error is on its line");
	harness.expect(irError->text.find(wavName) != std::wstring::npos,
		"the oversized impulse error names the file");
	harness.expect(irError->text.find(L"samples") != std::wstring::npos,
		"the oversized impulse error reports its declared sample size");
	const std::vector<float> irOutput = processDcBlock(irEngine, 1.0f, 1.0f, 480);
	harness.expectNear(irOutput[(size_t)478 * 2], 0.5f, 1e-3f,
		"the line after an oversized impulse response still runs");

	constexpr uint64_t configLimit = 16ull * 1024 * 1024;
	const std::wstring largeName = L"oversized-included.txt";
	writeSparseFile(harness, largeName, configLimit + 1);
	const std::wstring outerConfig = writeConfig(harness, L"oversized-include-config.txt",
		"Include: oversized-included.txt\n"
		"Preamp: -6.0206 dB\n");
	TraceCollector configTrace;
	FilterEngine configEngine;
	configEngine.setLoadTraceSink(&configTrace);
	initializeEngine(configEngine, 48000, 2, 480, outerConfig);

	const ConfigLoadTraceEntry* configError = nullptr;
	for (const ConfigLoadTraceEntry& entry : configTrace.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			configError = &entry;
	}
	harness.require(configError != nullptr, "a configuration larger than 16 MiB is malformed");
	harness.expectEqual(configError->line, 1, "the oversized Include error is on its line");
	harness.expect(configError->text.find(largeName) != std::wstring::npos,
		"the oversized configuration error names the file");
	harness.expect(configError->text.find(L"16777217") != std::wstring::npos,
		"the oversized configuration error reports its byte size");
	const std::vector<float> configOutput = processDcBlock(configEngine, 1.0f, 1.0f, 480);
	harness.expectNear(configOutput[(size_t)478 * 2], 0.5f, 1e-3f,
		"the line after an oversized Include still runs");
}

// Audit #348 A1: Include reads its file argument by the rule every file a
// line names shares, so the quotes and %VARIABLES% Convolution always took
// work here too, and an Include with nothing after it is reported rather
// than loading the configuration's own folder.
TEST_CASE(EngineOrchestrationTests, testIncludeTakesQuotesAndVariables)
{
	writeConfig(harness, L"included with spaces.txt", "Preamp: -6.0206 dB\n");
	writeConfig(harness, L"included-by-variable.txt", "Preamp: -6.0206 dB\n");
	_wputenv_s(L"EAPO_XT_TEST_INCLUDE_DIR", testDirectory().c_str());
	const std::wstring configPath = writeConfig(harness, L"include-dialect.txt",
		"Include: \"included with spaces.txt\"\n"
		"Include: %EAPO_XT_TEST_INCLUDE_DIR%\\included-by-variable.txt\n"
		"Include:   \n");

	TraceCollector collector;

	FilterEngine engine;
	engine.setLoadTraceSink(&collector);
	initializeEngine(engine, 48000, 2, 480, configPath);
	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 480);
	harness.expectNear(output[(size_t)478 * 2], 0.25f, 1e-3f,
		"the quoted include and the include through a variable both applied their -6 dB");

	std::vector<const ConfigLoadTraceEntry*> errors;
	for (const ConfigLoadTraceEntry& entry : collector.entries)
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::ParseError)
			errors.push_back(&entry);
	}
	harness.requireEqual(errors.size(), size_t(1), "only the empty include is an error");
	harness.expectEqual(errors[0]->line, 3, "reported on its own line");
	harness.expect(errors[0]->text.find(L"No configuration file was given") != std::wstring::npos,
		"as a missing path");
	_wputenv_s(L"EAPO_XT_TEST_INCLUDE_DIR", L"");
}

// Issue #477: an included file stayed open, without delete sharing, until
// every filter in it was set up, so the Editor could not save it while the
// reload its own save had woken was still running. The engine now lets go of
// the file once it has read it.
TEST_CASE(EngineOrchestrationTests, testIncludedFileCanBeReplacedWhileItsFiltersAreSetUp)
{
	writeConfig(harness, L"included-replaced-while-parsing.txt", "EapoTestReplaceThisFile: now\n");
	const std::wstring configPath = writeConfig(harness, L"includes-replaced-file.txt",
		"Include: included-replaced-while-parsing.txt\n");

	replaceError = ERROR_INVALID_FUNCTION;
	FilterEngine engine(testConfigCommands());
	initializeEngine(engine, 48000, 2, 480, configPath);
	harness.expectEqual(replaceError, DWORD(ERROR_SUCCESS),
		"a save of the included file goes through while the engine is still setting it up");
}

// Audit #250 A6/A3: the engine's registry surface (the config language's
// readRegDWORD here) goes through the injected port, so a config that reads
// the registry is deterministic under a fake - previously these functions
// could only ever see the live machine.
TEST_CASE(EngineOrchestrationTests, testConfigRegistryReadsGoThroughThePort)
{
	test::FakeRegistry registry;
	const std::wstring key = L"HKEY_CURRENT_USER\\Software\\EapoPortTest";
	registry.seedKey(key);
	registry.seedDword(key, L"gain", 6);

	const std::wstring configPath = writeConfig(harness, L"registry-port.txt",
		"Eval: g=readRegDWORD(\"HKEY_CURRENT_USER\\\\Software\\\\EapoPortTest\", \"gain\")\n"
		"Preamp: `-g` dB\n");
	FilterEngine engine;
	// The load resolves g = 6 from the seeded value and the preamp
	// attenuates by 6 dB.
	EngineSetup setup{EngineHost::Test};
	setup.sampleRate = 48000.0f;
	setup.inputChannelCount = 2;
	setup.realChannelCount = 2;
	setup.outputChannelCount = 2;
	setup.maxFrameCount = 16;
	setup.customPath = configPath;
	setup.deviceName = L"PortTest";
	setup.connectionName = L"File";
	setup.registry = &registry;
	engine.initialize(setup);

	const std::vector<float> output = processDcBlock(engine, 1.0f, 1.0f, 16);
	const float expected = static_cast<float>(std::pow(10.0, -6.0 / 20.0));
	harness.expectNear(output[(size_t)15 * 2], expected, 1e-4f,
		"readRegDWORD resolves through the injected fake registry");
}

TEST_CASE(EngineOrchestrationTests, testAnalysisFreezesDynamicVelvetAndLabelsTheSnapshot)
{
	const std::wstring dynamicPath = writeConfig(harness, L"analysis-velvet-dynamic.txt",
		"Velvet: Mode=Dynamic Amount=100% Length=27.5625ms "
		"Density=1088.435/s Evolution=5s Transition=250ms "
		"Decay=-60dB Variation=2050083136\n");
	const std::wstring staticPath = writeConfig(harness, L"analysis-velvet-static.txt",
		"Velvet: Mode=Static Amount=100% Length=27.5625ms "
		"Density=1088.435/s Evolution=5s Transition=250ms "
		"Decay=-60dB Variation=2050083136\n");

	FilterEngine analysis;
	analysis.setAnalysisMode(true);
	initializeEngine(analysis, 48000, 2, 256, dynamicPath);
	harness.expect(analysis.usedFrozenDynamicAnalysis(),
		"analysis freezes Dynamic Velvet to one deterministic kernel and labels the response");
	processDcBlock(analysis, 0.0f, 0.0f, 256);
	harness.expect(analysis.loadConfig(staticPath),
		"analysis can reload a static Velvet configuration");
	harness.expect(!analysis.usedFrozenDynamicAnalysis(),
		"a static Velvet response is not labelled as a frozen dynamic snapshot");

	FilterEngine runtime;
	initializeEngine(runtime, 48000, 2, 256, dynamicPath);
	harness.expect(!runtime.usedFrozenDynamicAnalysis(),
		"the real-time engine keeps Dynamic Velvet live and never reports an analysis snapshot");
}
