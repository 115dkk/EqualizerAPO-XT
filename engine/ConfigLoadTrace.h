/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
    Per-line facts collected while FilterEngine loads a configuration, so a UI
    (the Editor) can echo evaluation results next to the config rows: which If
    branch ran, what an Eval computed, which lines a false branch swallowed.
    Collection is off unless a sink is attached via
    FilterEngine::setLoadTraceSink; the APO runtime never attaches one, so the
    audio service pays nothing beyond a null check per reported event.
*/

#pragma once

#include <memory>
#include <string>
#include <vector>

struct ConfigLoadTraceEntry
{
	enum class Kind
	{
		// An If/ElseIf line. result says what happened to the condition;
		// active mirrors result == Result::True.
		Condition,
		// An Else line: active says whether the else-branch body executes.
		// result stays NotEvaluated (an Else has no expression).
		ElseBranch,
		// An Eval line: text carries the expression result, or the parser
		// message when error is set.
		Eval,
		// A line with inline `expression` segments: text carries the fully
		// substituted parameter string the downstream factories saw.
		InlineValue,
		// Any line a false branch swallowed before the other factories saw
		// it. Comment lines are not reported (they never execute anyway).
		SkippedLine,
		// A line whose command was recognised but whose parameters could not be
		// parsed, reported by the factory that owns the command. text carries the
		// reason and error is always set.
		//
		// This kind replaced a guess. The engine used to notice that a recognised
		// command had produced no filter and log "likely due to malformed
		// parameters", with a hand-maintained list of commands that legitimately
		// produce none - which meant the diagnosis was inferred from the outside by
		// the one place that cannot know why a parse failed, and a new filter with a
		// valid no-op path silently became a false warning until somebody added it
		// to the list.
		ParseError,
		// A line whose filter was built but threw while being set up
		// (IFilter::initialize). The whole configuration was then not applied:
		// the load rolls back and the previous configuration keeps running
		// (audit #348 TD-18). text carries the reason and error is always set.
		SetupError,
	};

	// How a Condition line's expression fared. NotEvaluated marks an ElseIf
	// whose chain was already satisfied (the engine short-circuits without
	// evaluating) and the ElseIf/Else-without-If misuse cases.
	enum class Result
	{
		True,
		False,
		NotEvaluated,
		Error,
	};

	// Absolute path of the config file the line is in (as the engine opened
	// it) and the 1-based line number within that file. Stamped by
	// FilterEngine::traceLoadEvent; factories fill only the fields below.
	std::wstring file;
	int line = 0;
	// The text of that line as the engine read it; stamped by FilterEngine::traceLoadEvent.
	std::wstring source;

	Kind kind = Kind::SkippedLine;
	Result result = Result::NotEvaluated;
	// Kind::Condition/ElseBranch: the branch body will execute.
	bool active = false;
	// Kind::Eval/InlineValue payload, or the parser error message.
	std::wstring text;
	bool error = false;
};

// What one line of a configuration came to in a check load (EngineSetup::check).
// Every line that is not blank is reported once, after the engine is done with
// it, including the lines no command claims: the engine passes over those
// without a word, and a check is the one reader that has to know.
struct ConfigLineFacts
{
	enum class Outcome
	{
		// No factory took the line, or it has no colon: the engine ignores it.
		Unclaimed,
		Consumed,
		Malformed,
		Produced,
	};

	std::wstring file;
	int line = 0;
	std::wstring source;
	// The trimmed text before the first colon; empty when there is no colon.
	std::wstring command;
	// The text after the colon as the command that took the line received it:
	// `expression` segments are replaced, except in the lines that run before
	// they are (Device, the If family, and Eval itself).
	std::wstring parameters;
	Outcome outcome = Outcome::Unclaimed;
	// The channel names that existed and those that were selected when the line
	// was read, before its own effect. Shared by the lines they hold for, which
	// are usually all of them.
	std::shared_ptr<const std::vector<std::wstring>> channelNames;
	std::shared_ptr<const std::vector<std::wstring>> selection;
	// Variables the line's expressions read although nothing had assigned them,
	// each named once per load. Such a variable has no value: it compares as
	// false and is written into the line as "void".
	std::vector<std::wstring> unsetVariables;
};

// Receives entries during FilterEngine::loadConfig. Calls arrive on whichever
// thread loads the configuration. With a caller-supplied custom path the load
// runs synchronously inside initialize()/loadConfig() and no registry
// notification worker is started, so a plain single-threaded collector is
// safe there (the Editor's analysis engine is exactly that case).
class ConfigLoadTraceSink
{
public:
	virtual ~ConfigLoadTraceSink() = default;
	virtual void addEntry(const ConfigLoadTraceEntry& entry) = 0;
	// Called in a check load only.
	virtual void addLine(const ConfigLineFacts& /*line*/) {}
};
