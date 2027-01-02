/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ConfigChecker.h"
#include "ReadBack.h"

#include <algorithm>
#include <exception>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>

#include "audio/ChannelLayout.h"
#include "engine/ConfigurationFileReader.h"
#include "engine/ConfigLoadTrace.h"
#include "engine/FilterEngine.h"
#include "filters/ChannelCommand.h"
#include "filters/CopyCommand.h"
#include "filters/DeviceCommand.h"
#include "filters/DitherCommand.h"
#include "filters/ConfigCommands.h"
#include "filters/HilbertCommand.h"
#include "filters/MultiConvolutionCommand.h"
#include "filters/NewChannelCommand.h"
#include "filters/SendCommand.h"
#include "filters/StageCommand.h"
#include "filters/VSTPluginCommand.h"
#include "parser/NumericText.h"
#include "services/security/ConfigFileReference.h"
#include "text/WideString.h"

namespace eapo::configcheck
{
namespace
{
namespace fs = std::filesystem;
using std::set;
using std::string;
using std::vector;
using std::wstring;
using std::wstring_view;
using Kind = ConfigLoadTraceEntry::Kind;
using Outcome = ConfigLineFacts::Outcome;
using enum Severity;

constexpr unsigned maxChannels = 128;

// Plug-in state can be both large and private. Drop the payload even when
// the word occurs early enough that truncating the line would not hide it.
wstring excerpt(const wstring& value)
{
	constexpr size_t limit = 160;
	const size_t chunk = text::toLower(value.substr(0, limit + 9)).find(L"chunkdata");
	if (chunk <= limit - 12)
		return value.substr(0, chunk + 9) + L"...";
	if (value.size() <= limit)
		return value;
	size_t end = limit - 3;
	if (value[end - 1] >= 0xd800 && value[end - 1] <= 0xdbff)
		end--;
	return value.substr(0, end) + L"...";
}

wstring quote(const wstring& value)
{
	return L"\"" + excerpt(value) + L"\"";
}

wstring firstWord(const wstring& value)
{
	return value.substr(0, value.find_first_of(L" \t"));
}

bool digits(const wstring& value)
{
	return !value.empty() && value.find_first_not_of(L"0123456789") == wstring::npos;
}

bool sameFile(const wstring& left, const wstring& right)
{
	if (left.empty() || right.empty())
		return false;
	std::error_code error;
	return fs::path(left).lexically_normal() == fs::path(right).lexically_normal()
		|| fs::equivalent(left, right, error);
}

size_t distanceTo(const wstring& from, const wstring& to, size_t limit)
{
	if (from.size() > to.size() + limit || to.size() > from.size() + limit)
		return limit + 1;
	vector<size_t> row(to.size() + 1);
	std::iota(row.begin(), row.end(), size_t{0});
	for (const auto c : from)
	{
		size_t diagonal = row[0];
		row[0]++;
		for (size_t j = 1; j < row.size(); j++)
		{
			const size_t next = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (c != to[j - 1])});
			diagonal = row[j];
			row[j] = next;
		}
	}
	return row.back();
}

wstring closest(const wstring& word, const set<wstring>& choices, size_t limit)
{
	const wstring lower = text::toLower(word);
	wstring result;
	for (const auto& choice : choices)
	{
		const size_t distance = distanceTo(lower, text::toLower(choice), limit);
		if (distance <= limit)
		{
			if (distance == 0)
				return choice;
			result = choice;
			limit = distance - 1;
		}
	}
	return result;
}

bool exportHeading(const wstring& line)
{
	const auto lower = text::toLower(line);
	if (lower.starts_with(L"equalizer:"))
	{
		const auto value = text::trim(lower.substr(10));
		return value.empty() || value.find_first_of(L"+-0123456789") != 0;
	}
	static constexpr wstring_view headings[] = {
		L"filter settings file", L"room eq v", L"dated:", L"notes:", L"equaliser:",
		L"no measurement", L"average ", L"measurement", L"target "
	};
	return std::any_of(std::begin(headings), std::end(headings), [&](auto heading) {
		return lower.starts_with(heading);
	});
}

wstring otherCommand(const wstring& word)
{
	static const std::map<wstring, wstring> spellings = {
		{L"peq", L"Filter: ON PK"}, {L"eq", L"Filter: ON PK"}, {L"pk", L"Filter: ON PK"},
		{L"peak", L"Filter: ON PK"}, {L"peaking", L"Filter: ON PK"},
		{L"lowshelf", L"Filter: ON LS"}, {L"highshelf", L"Filter: ON HS"},
		{L"lowpass", L"Filter: ON LP"}, {L"highpass", L"Filter: ON HP"}, {L"notch", L"Filter: ON NO"},
		{L"gain", L"Preamp:"}, {L"volume", L"Preamp:"},
		{L"reverb", L"Convolution:"}, {L"echo", L""}, {L"balance", L"Copy:"}, {L"mute", L"Copy: L=0 R=0"},
		{L"crossfeed", L"Copy:"}, {L"bass", L"BassShape:"}, {L"treble", L"TrebleLift:"},
		{L"equalizer", L"GraphicEQ:"},
	};
	const auto found = spellings.find(text::toLower(word));
	if (found == spellings.end())
		return {};
	const wstring known = closest(word, config::knownConfigCommands(), 0);
	if (!known.empty())
		return L"The engine ignores this line. Write " + quote(known + L":") + L" instead.";
	wstring message = L"XT has no command called " + quote(word) + L".";
	if (!found->second.empty())
		message += L" Use " + quote(found->second) + L" instead.";
	return message;
}

bool hasUnit(const wstring& rest)
{
	std::wistringstream stream(text::toLower(rest));
	wstring word;
	bool afterNumber = false;
	bool afterQ = false;
	while (stream >> word)
	{
		const auto value = numeric_text::readNumber(word);
		if ((afterQ && value.length) || (word.starts_with(L'q') && numeric_text::parseNumber(word.substr(1))))
			return true;
		if (afterNumber || value.length)
		{
			const auto unit = word.substr(value.length);
			if (unit == L"db" || unit == L"hz" || unit == L"khz" || unit == L"ms" || unit == L"%")
				return true;
		}
		afterNumber = value.length == word.size();
		afterQ = word == L"q";
	}
	return false;
}

bool looksLikeParameters(const wstring& command, const wstring& rest)
{
	if (rest.empty() || rest.find_first_of(L"0123456789=") != wstring::npos)
		return true;
	const auto first = text::toLower(firstWord(rest));
	if (first == L"all" || first == L"on" || first == L"off" || StageCommand::isKnownStage(first))
		return true;
	if (command == L"Dither")
	{
		DitherCommand dither;
		wstring error;
		return DitherCommand::parse(command, rest, dither, error);
	}
	if (command == L"Channel")
	{
		static const auto positions = ChannelLayout::getChannelNames(ChannelLayout::namedPositionCount, ChannelLayout::namedPositionMask);
		ChannelCommand selector;
		ChannelCommand::parse(command, rest, selector);
		return !ChannelCommand::selectedIndices(selector.channels, positions).empty();
	}
	const size_t dot = rest.find_last_of(L'.');
	return dot != wstring::npos && dot + 1 < rest.size() && std::iswalnum(rest[dot + 1]);
}

wstring branchName(const wstring& key)
{
	const auto lower = text::toLower(key);
	if (lower == L"end" || lower == L"endif")
		return L"EndIf";
	if (lower == L"elif" || lower == L"elseif" || lower == L"else if")
		return L"ElseIf";
	return {};
}

// The same decision determines both the severity of an unclaimed line and
// whether a file full of almost-correct commands should be checked at all.
wstring intendedCommand(const wstring& line)
{
	const size_t colon = line.find(L':');
	const wstring key = text::trim(line.substr(0, colon));
	const wstring word = firstWord(key);
	if (word.empty())
		return {};
	const auto& commands = config::knownConfigCommands();
	if (colon == wstring::npos)
	{
		auto known = branchName(word);
		if (known.empty())
			known = closest(word, commands, 0);
		// Many commands are everyday words, and a note may begin with one.
		const wstring rest = text::trim(line.substr(word.size()));
		if (!known.empty() && looksLikeParameters(known, rest))
			return L"The colon is missing. Write " + quote(known + L":") + L" even when there are no parameters.";
		if (!hasUnit(rest))
			return {};
	}
	else if (key.find_first_of(L"\u200b\u200c\u200d\u2060\ufeff") != wstring::npos)
	{
		return L"The command name contains an invisible character. Retype the name before the colon.";
	}
	if (text::toLower(word) != L"equalizer" || line.find_first_of(L"0123456789") != wstring::npos)
	{
		const auto message = otherCommand(word);
		if (!message.empty())
			return message;
	}
	if (colon == wstring::npos)
		return {};
	auto known = branchName(key);
	if (known.empty())
		known = closest(key, commands, key.size() < 4 ? 0 : key.size() < 5 ? 1 : 2);
	if (!known.empty())
		return L"The engine ignores " + quote(key) + L". Write " + quote(known + L":") + L" instead.";
	return {};
}

bool looksLikeConfig(const vector<wstring>& lines)
{
	size_t total = 0;
	size_t commands = 0;
	size_t meant = 0;
	for (const auto& raw : lines)
	{
		const auto line = text::trim(raw);
		if (line.empty() || line.starts_with(L'#'))
			continue;
		total++;
		if (exportHeading(line))
			continue;
		const auto colon = line.find(L':');
		if (colon != wstring::npos && !config::canonicalCommand(line.substr(0, colon)).empty())
			commands++;
		else if (!intendedCommand(line).empty())
			meant++;
	}
	// One line that only resembles a command is more likely a note.
	return (commands != 0 || meant >= 2) && 10 * (commands + meant) >= 3 * total;
}

vector<wstring> decodeUtf16(string bytes)
{
	const bool bom = bytes.starts_with("\xff\xfe") || bytes.starts_with("\xfe\xff");
	const bool bigEndian = bytes.starts_with("\xfe\xff") || (!bom && bytes.starts_with('\0'));
	if (bom)
		bytes.erase(0, 2);
	if (bigEndian)
	{
		for (size_t i = 1; i < bytes.size(); i += 2)
			std::swap(bytes[i - 1], bytes[i]);
	}
	return text::split(text::fromUtf16Le(bytes), L'\n');
}

bool isUtf16(const string& bytes)
{
	return bytes.starts_with("\xff\xfe") || bytes.starts_with("\xfe\xff") || bytes.find('\0') != string::npos;
}

struct Trace : ConfigLoadTraceSink
{
	vector<ConfigLineFacts> lines;
	vector<wstring> deviceChannels;
	vector<ConfigLoadTraceEntry> errors;
	std::map<wstring, set<wstring>> includes;
	bool cutShort = false;

	void addEntry(const ConfigLoadTraceEntry& entry) override
	{
		if (entry.error)
			errors.push_back(entry);
	}

	void addLine(const ConfigLineFacts& facts) override
	{
		if (text::trim(facts.source).starts_with(L'#'))
			return;
		if (facts.command == L"Include" && facts.outcome == Outcome::Consumed)
			includes[facts.file].insert(ConfigFileReference::resolve(facts.file, facts.parameters));
		lines.push_back(facts);
	}

	bool reached(const wstring& file) const
	{
		// Even an empty included file, which has no line facts, was reached.
		for (const auto& [parent, children] : includes)
		{
			for (const auto& child : children)
				if (sameFile(child, file))
					return true;
		}
		return false;
	}

	set<wstring> filesToCheck(const CheckRequest& request) const
	{
		set<wstring> files = {request.file};
		set<wstring> visited;
		if (request.extent == Extent::Tree)
		{
			for (const auto& line : lines)
				files.insert(line.file);
			return files;
		}
		for (const auto& line : lines)
			if (visited.insert(line.file).second && sameFile(line.file, request.file))
				files.insert(line.file);
		if (request.extent == Extent::WithIncludes)
		{
			vector<wstring> pending(files.begin(), files.end());
			while (!pending.empty())
			{
				const auto it = includes.find(pending.back());
				pending.pop_back();
				if (it != includes.end())
				{
					for (const auto& child : it->second)
						if (files.insert(child).second)
							pending.push_back(child);
				}
			}
		}
		return files;
	}
};

Trace load(const wstring& path, const wstring& file, const string& bytes, unsigned channels)
{
	Trace trace;
	FilterEngine engine;
	EngineSetup setup{EngineHost::Benchmark};
	setup.inputChannelCount = channels;
	setup.realChannelCount = channels;
	setup.outputChannelCount = channels;
	setup.channelMask = channels == 2 ? ChannelLayout::getDefaultChannelMask(2) : ChannelLayout::namedPositionMask;
	setup.maxFrameCount = 64;
	setup.deviceName = L"High Definition Audio Device (USB)";
	setup.connectionName = L"Speakers";
	setup.deviceGuid = L"{01234567-89ab-cdef-0123-456789abcdef}";
	trace.deviceChannels = ChannelLayout::getChannelNames(channels, setup.channelMask);
	setup.customPath = path;
	setup.check = ConfigCheckLoad{file, bytes};
	engine.setLoadTraceSink(&trace);
	engine.initialize(setup);
	engine.setLoadTraceSink(nullptr);
	trace.cutShort = engine.wasCheckCutShort();
	return trace;
}

struct Diagnostics
{
	vector<Finding> findings;
	bool complete = false;

	template<class Line>
	void add(const Line& line, Severity severity, const wstring& message)
	{
		findings.push_back({severity, line.file, line.line, excerpt(text::trim(line.source)), message});
	}

	template<class Line>
	void missing(const Line& line, const wstring& message)
	{
		add(line, complete ? Error : Warning, complete ? message : message + L" The including file may define it.");
	}
};

bool dependsOnDevice(const wstring& source)
{
	return source.find(L"deviceName") != wstring::npos || source.find(L"connectionName") != wstring::npos
		|| source.find(L"deviceGuid") != wstring::npos;
}

bool expressionFailed(const ConfigLoadTraceEntry& entry)
{
	return entry.kind == Kind::Eval || entry.kind == Kind::InlineValue
		|| (entry.kind == Kind::ParseError && entry.refusal == ConfigRefusal::ConditionEvaluation);
}

void engineError(const ConfigLoadTraceEntry& entry, bool failedExpression, Diagnostics& out)
{
	if (text::trim(entry.source).starts_with(L'#'))
		return;
	const auto severity = failedExpression && dependsOnDevice(entry.source) ? Warning : Error;
	if (entry.kind == Kind::ParseError)
	{
		// Copy reports only its first unknown source, NewChannel combines
		// names, and Stage includes comment words. Check them individually
		// before intersecting the results from the two layouts.
		if (entry.refusal == ConfigRefusal::UnknownCopySource || entry.refusal == ConfigRefusal::InvalidChannelName
			|| entry.refusal == ConfigRefusal::UnknownStage)
			return;
		// Keep the reason around a long quoted path, notably the file-open
		// error after it. Only source excerpts are limited to 160 characters.
		wstring reason = entry.text;
		const auto first = reason.find(L'"');
		const auto last = reason.rfind(L'"');
		if (first != wstring::npos && first < last)
			reason.replace(first + 1, last - first - 1, excerpt(reason.substr(first + 1, last - first - 1)));
		else
			reason = excerpt(reason);
		const wstring message = L"The engine rejects this line: " + reason + (reason.ends_with(L'.') ? L"" : L".");
		out.add(entry, severity, message);
	}
	else if (entry.kind == Kind::Eval || entry.kind == Kind::InlineValue)
	{
		// InlineValue carries the substituted line even on failure, not an
		// error message. In particular it can contain a plug-in's state.
		wstring message = L"The expression could not be evaluated";
		if (entry.kind == Kind::Eval && !entry.text.empty())
			message += L": " + excerpt(entry.text);
		if (!message.ends_with(L'.'))
			message += L'.';
		out.add(entry, severity, message);
	}
}

bool hasDecimalComma(const wstring& value)
{
	for (size_t i = 1; i + 1 < value.size(); i++)
	{
		if (value[i] == L'#' && std::iswspace(value[i - 1]))
			break;
		if (value[i] != L',' || !std::iswdigit(value[i - 1]) || !std::iswdigit(value[i + 1]))
			continue;
		size_t end = i + 2;
		while (end < value.size() && std::iswdigit(value[end]))
			end++;
		if (end - i - 1 != 3)
			return true;
	}
	return false;
}

void warnComment(const ConfigLineFacts& line, Diagnostics& out)
{
	out.add(line, Warning, L"A # starts a comment only at the start of a line. This line works, but on others the text after # becomes "
		L"part of a name or a path. Give the comment a line of its own.");
}

void checkReading(const ConfigLineFacts& line, bool decimalComma, Diagnostics& out)
{
	if (line.command.starts_with(L"Filter"))
	{
		const auto suffix = text::trim(line.command.substr(6));
		if (line.outcome != Outcome::Produced && !suffix.empty() && !digits(suffix))
			out.add(line, Error, L"The engine reads " + quote(line.command) + L" as a Filter line. Use \"Filter:\" or \"Filter 1:\".");
		if (line.outcome == Outcome::Consumed)
		{
			std::wistringstream input(line.parameters);
			wstring state;
			wstring type;
			input >> state >> type;
			if (state != L"OFF" && !(state == L"ON" && type == L"None"))
				out.add(line, Error, L"This filter does nothing. Start the parameters with ON in capitals followed by the filter type.");
			return;
		}
	}
	if (line.outcome == Outcome::Malformed)
		return;
	const auto reading = readBack(line.command, line.parameters, {decimalComma});
	if (!reading)
		return;
	for (const auto& note : reading->notes)
		out.add(line, Error, note);
	if (reading->lost.empty() || !reading->notes.empty())
		return;
	if (reading->lost.front().starts_with(L'#'))
	{
		warnComment(line, out);
		return;
	}
	wstring message = L"Only part of this line is read: the engine takes it as " + quote(reading->reading)
		+ L". Nothing reads " + quote(text::join(reading->lost, L" ")) + L".";
	if (line.command == L"Copy")
		message += L" An assignment must not contain spaces.";
	out.add(line, Error, message);
}

wstring likelyChannel(const wstring& name)
{
	static const std::map<wstring, wstring> aliases = {
		{L"FL", L"L"}, {L"FR", L"R"}, {L"FC", L"C"}, {L"SW", L"LFE"}, {L"SUB", L"LFE"},
		{L"SUBWOOFER", L"LFE"}, {L"BL", L"RL"}, {L"BR", L"RR"}, {L"BC", L"RC"},
		{L"LEFT", L"L"}, {L"RIGHT", L"R"}, {L"CENTER", L"C"}, {L"CENTRE", L"C"},
		{L"LS", L"SL"}, {L"RS", L"SR"}, {L"TBL", L"TRL"}, {L"TBR", L"TRR"}, {L"TBC", L"TRC"},
	};
	const wstring upper = text::toUpper(name);
	const auto alias = aliases.find(upper);
	if (alias != aliases.end())
		return alias->second;
	static const auto positions = ChannelLayout::getChannelNames(ChannelLayout::namedPositionCount, ChannelLayout::namedPositionMask);
	if (upper != name && ChannelLayout::getChannelIndex(upper, positions, true) >= 0)
		return upper;
	return {};
}

bool numericPrefix(const ConfigLineFacts& line, const wstring& word, Diagnostics& out)
{
	if (word.empty() || !std::iswdigit(word.front()) || digits(word))
		return false;
	out.add(line, Error, L"The engine reads only the channel number at the start of " + quote(word)
		+ L". Use a number alone or a name that starts with a letter.");
	return true;
}

wstring otherCase(const ConfigLineFacts& line, const wstring& word, size_t first = 0)
{
	const auto upper = text::toUpper(word);
	for (size_t i = first; i < line.channelNames->size(); i++)
	{
		const auto& name = (*line.channelNames)[i];
		if (name != word && text::toUpper(name) == upper)
			return name;
	}
	return {};
}

void checkSource(const ConfigLineFacts& line, const wstring& role, const wstring& word, Diagnostics& out)
{
	if (numericPrefix(line, word, out) || ChannelLayout::getChannelIndex(word, *line.channelNames, true) >= 0)
		return;
	wstring message = role + L" channel " + quote(word) + L" does not exist here.";
	auto suggestion = otherCase(line, word);
	if (suggestion.empty())
		suggestion = likelyChannel(word);
	if (!suggestion.empty())
		message += L" Did you mean " + quote(suggestion) + L"?";
	out.missing(line, message);
}

bool startsComment(const wstring& word)
{
	return word.starts_with(L'#');
}

void checkSelection(const ConfigLineFacts& line, Diagnostics& out)
{
	ChannelCommand selector;
	ChannelCommand::parse(line.command, line.parameters, selector);
	const auto comment = std::find_if(selector.channels.begin(), selector.channels.end(), startsComment);
	if (comment != selector.channels.end())
	{
		selector.channels.erase(comment, selector.channels.end());
		if (selector.channels.empty())
		{
			out.add(line, Error, L"Channel has no selector before #. Name the channels before starting a separate comment line.");
			return;
		}
		warnComment(line, out);
	}
	// Use the union for this sentence so it stays the same for both loads.
	static const auto positions = ChannelLayout::getChannelNames(maxChannels, ChannelLayout::namedPositionMask);
	// A virtual channel can occupy slot 129 in the synthetic wide load.
	// Numeric selectors refer to device positions for this check.
	const auto selects = [&](const wstring& word) {
		return word == L"ALL" || ChannelLayout::getChannelIndex(word, digits(word) ? positions : *line.channelNames, true) >= 0;
	};
	const bool none = std::none_of(selector.channels.begin(), selector.channels.end(), selects)
		&& ChannelCommand::selectedIndices(selector.channels, positions).empty();
	for (const auto& word : selector.channels)
	{
		if (numericPrefix(line, word, out))
			continue;
		// SUB can select the physical LFE on one device and nothing on
		// another. Neither spelling selects a lower-case virtual "sub".
		const auto differentCase = otherCase(line, word);
		if (!differentCase.empty())
		{
			out.add(line, Error, L"Channel reads names in capitals, so it cannot select " + quote(differentCase)
				+ L". Create it as " + quote(word) + L".");
			continue;
		}
		if (selects(word))
			continue;
		wstring message = quote(word) + L" names no channel here.";
		const auto suggestion = likelyChannel(word);
		if (!suggestion.empty())
			message += L" Did you mean " + quote(suggestion) + L"?";
		if (none)
			message += L" No channel is selected, so the filters below do nothing.";
		if (digits(word))
			out.add(line, Error, message);
		else
			out.missing(line, message);
	}
}

void checkNewChannels(const ConfigLineFacts& line, const vector<wstring>& deviceChannels, Diagnostics& out)
{
	NewChannelCommand parsed;
	NewChannelCommand::parse(line.command, line.parameters, parsed);
	for (const auto& name : parsed.names)
	{
		const auto problem = NewChannelCommand::judgeName(name, deviceChannels);
		if (problem != NewChannelCommand::Problem::None)
			out.add(line, Error, L"The engine rejects this line: " + quote(name) + L" " + NewChannelCommand::describe(problem) + L".");
		if (startsComment(name))
			out.add(line, Error, L"NewChannel takes # and the words after it as channel names. Give the comment a line of its own.");
	}
}

void checkTarget(const ConfigLineFacts& line, const wstring& target, size_t deviceCount,
	const set<wstring>& later, Diagnostics& out)
{
	if (numericPrefix(line, target, out) || ChannelLayout::resolveTarget(target, *line.channelNames).index >= 0)
		return;
	const auto differentCase = otherCase(line, target, deviceCount);
	if (!differentCase.empty())
	{
		out.add(line, Error, quote(target) + L" creates a second virtual channel. Match the case of " + quote(differentCase) + L".");
		return;
	}
	if (later.contains(target))
		return;
	const auto suggestion = likelyChannel(target);
	if (!suggestion.empty())
		out.add(line, Warning, quote(target) + L" creates a new virtual channel that nothing plays. Did you mean " + quote(suggestion) + L"?");
	else if (text::toUpper(target) == L"ALL")
		out.add(line, Warning, quote(target) + L" creates a new virtual channel that nothing plays. Assign each output separately.");
}

void checkAssignments(const ConfigLineFacts& line, const vector<Assignment>& assignments,
	size_t deviceCount, const set<wstring>& later, Diagnostics& out)
{
	for (const auto& assignment : assignments)
	{
		const auto& target = assignment.targetChannel;
		if (line.command == L"Copy")
			checkTarget(line, target, deviceCount, later, out);
		else
		{
			// A Send names channels on another device. We can only suggest
			// its likely spelling, not check that device's channel list.
			const auto suggestion = likelyChannel(target);
			if (!suggestion.empty())
				out.add(line, Warning, L"Send names " + quote(target) + L" on the receiving device. Did you mean " + quote(suggestion) + L"?");
		}
		for (const auto& term : assignment.sourceSum)
		{
			if (!term.channel.empty())
				checkSource(line, line.command + L" source", term.channel, out);
			else if (term.factor != 0 || term.isDecibel)
			{
				const wstring value = serializeCopyAssignments({{target, {term}}});
				out.add(line, Warning, quote(value) + L" writes a constant (a DC offset). To scale the channel write "
					+ quote(value + L"*" + target) + L".");
			}
		}
	}
}

void checkRouting(const ConfigLineFacts& line, const vector<wstring>& deviceChannels, const set<wstring>& later, Diagnostics& out)
{
	if ((line.command == L"Copy" || line.command == L"Send" || line.command == L"MultiConvolution")
		&& std::any_of(line.parameters.begin(), line.parameters.end(), [](wchar_t c) { return c != L' ' && std::iswspace(c); }))
		out.add(line, Error, L"Whitespace such as a tab can become part of a channel name. Use ordinary blanks between assignments.");
	if (line.command == L"Channel")
		checkSelection(line, out);
	else if (line.command == L"NewChannel")
		checkNewChannels(line, deviceChannels, out);
	else if (line.command == L"Copy")
		checkAssignments(line, parseCopyAssignments(line.parameters), deviceChannels.size(), later, out);
	else if (line.command == L"MultiConvolution")
	{
		MultiConvolutionCommand command;
		if (!MultiConvolutionCommand::parse(line.command, line.parameters, command))
			return;
		if (command.isSimpleForm() && command.mappings.front().targetChannel.find(L'=') != wstring::npos)
			out.add(line, Error, L"MultiConvolution takes " + quote(command.mappings.front().targetChannel)
				+ L" as one channel name, not a mapping. Use an impulse response channel number as in \"L=0\".");
		else if (line.outcome == Outcome::Produced)
			for (const auto& mapping : command.mappings)
				checkTarget(line, mapping.targetChannel, deviceChannels.size(), later, out);
	}
	else if (line.command == L"Send")
	{
		SendCommand command;
		if (SendCommand::parse(line.command, line.parameters, command))
			checkAssignments(line, command.assignments, deviceChannels.size(), later, out);
	}
	else if (line.command == L"Hilbert")
	{
		HilbertCommand command;
		if (!HilbertCommand::parse(line.command, line.parameters, command))
			return;
		for (const auto& name : command.shiftedChannels)
			if (name != L"ALL")
				checkSource(line, L"Hilbert Shift", name, out);
		for (const auto& name : command.alignedChannels)
			checkSource(line, L"Hilbert Align", name, out);
	}
}

void rememberNames(const ConfigLineFacts& line, set<wstring>& later)
{
	if (line.outcome == Outcome::Unclaimed || line.outcome == Outcome::Malformed)
		return;
	const auto parameters = line.command == L"VSTPlugin" ? excerpt(line.parameters) : line.parameters;
	constexpr wstring_view delimiters = L" \t,=+*;\"";
	size_t i = parameters.find_first_not_of(delimiters);
	while (i != wstring::npos)
	{
		const size_t end = parameters.find_first_of(delimiters, i);
		later.insert(parameters.substr(i, end - i));
		i = parameters.find_first_not_of(delimiters, end);
	}
}

bool recordAssignments(const wstring& expression, set<wstring>& known)
{
	bool assigned = false;
	bool inString = false;
	for (size_t i = 0; i < expression.size(); i++)
	{
		if (expression[i] == L'"')
			inString = !inString;
		if (inString && expression[i] == L'\\' && i + 1 < expression.size())
		{
			i++;
			continue;
		}
		if (inString || expression[i] != L'=' || i == 0 || (i + 1 < expression.size() && expression[i + 1] == L'=')
			|| wstring_view(L"=!<>+-*/").find(expression[i - 1]) != wstring_view::npos)
			continue;
		assigned = true;
		size_t end = i;
		while (end && std::iswspace(expression[end - 1]))
			end--;
		size_t start = end;
		while (start && (std::iswalnum(expression[start - 1]) || expression[start - 1] == L'_'))
			start--;
		if (end > start)
			known.insert(expression.substr(start, end - start));
	}
	return assigned;
}

void checkExpression(const ConfigLineFacts& line, const set<wstring>& known, bool failed, Diagnostics& out)
{
	if (!failed)
	{
		for (const auto& name : line.unsetVariables)
		{
			wstring message = quote(name) + L" has no value here: == is false and != is true.";
			if (name.size() >= 3)
			{
				const auto suggestion = closest(name, known, name.size() < 5 ? 1 : 2);
				if (!suggestion.empty() && suggestion != name)
					message += L" Did you mean " + quote(suggestion) + L"?";
			}
			if (line.source.find(L"!=") != wstring::npos)
				out.add(line, Warning, message);
			else
				out.missing(line, message);
		}
	}
	// InlineExpression treats a backtick immediately after a backslash as
	// literal, even if another backslash precedes that one.
	size_t count = 0;
	for (size_t i = 0; i < line.source.size(); i++)
		if (line.source[i] == L'`' && (i == 0 || line.source[i - 1] != L'\\'))
			count++;
	if (count % 2 != 0)
		out.add(line, Error, L"An unmatched backtick leaves an expression unfinished. Put a backtick on each side.");
	if (count && (line.command == L"If" || line.command == L"ElseIf" || line.command == L"Device"))
		out.add(line, Error, L"Backticks are not replaced in " + quote(line.command) + L". Write the expression or device pattern without backticks.");
}

void checkStage(const ConfigLineFacts& line, Diagnostics& out)
{
	StageCommand parsed;
	StageCommand::parse(line.command, line.parameters, parsed);
	if (parsed.stages.empty() || startsComment(parsed.stages.front()))
	{
		out.add(line, Error, L"An empty Stage matches nothing, so the lines below are skipped. Specify pre-mix, post-mix or capture.");
		return;
	}
	for (const auto& stage : parsed.stages)
	{
		if (startsComment(stage))
		{
			warnComment(line, out);
			break;
		}
		if (!StageCommand::isKnownStage(stage))
			out.add(line, Error, L"The engine rejects this line: unknown stage " + quote(stage) + L"; the stages are pre-mix, post-mix and capture.");
	}
}

struct Devices
{
	const CheckRequest& request;
	std::optional<vector<wstring>> names;

	void check(const ConfigLineFacts& line, bool insideIf, Diagnostics& out)
	{
		const auto parsed = DeviceCommand::fromPattern(line.parameters);
		if (insideIf && !parsed.matches(L""))
			out.add(line, Error, L"Device applies even when the If is false, and a device mismatch skips EndIf and leaves later lines inside the If. Put the If inside the Device block.");
		if (parsed.patterns.empty())
		{
			out.add(line, Error, L"An empty Device pattern matches nothing, so the lines below are skipped. Use \"Device: all\" for all devices.");
			return;
		}
		DeviceCommand usable;
		bool quoted = false;
		bool comment = false;
		for (const auto& group : parsed.patterns)
		{
			if (std::any_of(group.begin(), group.end(), startsComment))
				comment = true;
			else if (std::any_of(group.begin(), group.end(), [](const auto& word) { return word.find(L'"') != wstring::npos; }))
				quoted = true;
			else
				usable.patterns.push_back(group);
		}
		const auto severity = usable.patterns.empty() ? Error : Warning;
		if (quoted)
			out.add(line, severity, L"Device compares quotes literally. Remove the quotes around the pattern.");
		if (comment)
			out.add(line, severity, L"Device treats the trailing # and comment as part of the pattern, so it will not match. Put the comment on its own line.");
		if (!usable.patterns.empty() && request.deviceStrings && !usable.matches(L""))
		{
			if (!names)
				names = request.deviceStrings();
			if (std::any_of(names->begin(), names->end(), [&](const auto& name) { return usable.matches(name); }))
				return;
			wstring message = L"This pattern matches no device on this computer.";
			vector<wstring> examples;
			for (const auto& name : *names)
			{
				if (examples.size() == 8)
					break;
				examples.push_back(quote(name));
			}
			if (!examples.empty())
				message += L" Available devices: " + text::join(examples, L", ") + L".";
			out.add(line, Warning, message);
		}
	}
};

void checkPlugin(const ConfigLineFacts& line, Diagnostics& out)
{
	const auto parsed = VSTPluginCommand::parse(line.parameters);
	if (!parsed.valid)
		return;
	if (parsed.hasBusContract)
	{
		for (const auto& name : parsed.inputChannels)
			if (name != L"-")
				checkSource(line, L"VSTPlugin InputChannels", name, out);
		for (const auto& name : parsed.outputChannels)
			if (name != L"-")
				checkSource(line, L"VSTPlugin OutputChannels", name, out);
		return;
	}
	const auto words = text::splitQuoted(line.parameters, L' ');
	for (size_t i = 0; i < words.size(); )
	{
		const auto& key = words[i++];
		if (i == words.size())
		{
			out.add(line, Error, L"The last VSTPlugin word has no value. Write a value after each key.");
			break;
		}
		const auto& value = words[i++];
		if (key == L"Library" || key == L"ChunkData")
			continue;
		if (key == L"InputChannels" || key == L"OutputChannels")
			out.add(line, Error, quote(key) + L" does not route channels without Input and Output. Specify both bus layouts.");
		else if (key == L"StereoInput")
		{
			if (value != L"0" && value != L"1" && value != L"true" && value != L"false")
				out.add(line, Error, L"Use \"StereoInput 1\" for stereo input or \"StereoInput 0\" to turn it off.");
		}
		else
		{
			// In the legacy ParamName form the second word is the actual
			// parameter name. Let the codec tell us whether it used that name.
			const bool triple = i < words.size() && !numeric_text::parseNumber(value) && parsed.paramMap.contains(value);
			const auto& number = triple ? words[i++] : value;
			if (number.find(L',') != wstring::npos && numeric_text::parseNumber(number))
				out.add(line, Error, L"VSTPlugin stops reading a parameter value at the decimal comma. Use a decimal point.");
		}
	}
}

bool order(const Finding& a, const Finding& b)
{
	return std::tie(a.file, a.line, a.severity, a.message) < std::tie(b.file, b.line, b.severity, b.message);
}

vector<Finding> analyze(const Trace& trace, Devices& devices, bool complete)
{
	Diagnostics out;
	out.complete = complete;
	const auto files = trace.filesToCheck(devices.request);
	set<std::pair<wstring, int>> failedExpressions;
	for (const auto& error : trace.errors)
		if (expressionFailed(error))
			failedExpressions.emplace(error.file, error.line);
	for (const auto& error : trace.errors)
		if (files.contains(error.file))
			engineError(error, failedExpressions.contains({error.file, error.line}), out);

	set<wstring> decimalComma;
	set<wstring> later;
	for (auto it = trace.lines.rbegin(); it != trace.lines.rend(); it++)
	{
		if (files.contains(it->file))
		{
			if ((it->command.starts_with(L"Filter") || it->command == L"Preamp" || it->command == L"Delay"
				|| it->command == L"LoudnessCorrection" || it->command == L"GraphicEQ") && hasDecimalComma(it->parameters))
				decimalComma.insert(it->file);
			if (!failedExpressions.contains({it->file, it->line}))
				checkRouting(*it, trace.deviceChannels, later, out);
		}
		rememberNames(*it, later);
	}

	set<wstring> known = {L"inputChannelCount", L"outputChannelCount", L"sampleRate", L"deviceName",
		L"connectionName", L"deviceGuid", L"stage", L"pi", L"e"};
	std::map<wstring, int> notes;
	std::map<wstring, int> ifDepth;
	for (const auto& line : trace.lines)
	{
		const bool condition = line.command == L"If" || line.command == L"ElseIf";
		const bool assigned = (condition || line.command == L"Eval") && recordAssignments(line.parameters, known);
		if (!files.contains(line.file))
			continue;
		if (line.outcome == Outcome::Unclaimed)
		{
			const auto source = text::trim(line.source);
			if (text::toLower(source).starts_with(L"notes:"))
				notes[line.file] = line.line;
			else if (notes.contains(line.file) && notes[line.file] + 1 == line.line && line.command.empty())
				notes[line.file] = line.line;
			else if (!exportHeading(source))
			{
				const auto message = intendedCommand(source);
				if (message.empty())
					out.add(line, Warning, L"This line does nothing. Start it with # if it is a comment.");
				else
					out.add(line, Error, message);
			}
			continue;
		}
		const bool failed = failedExpressions.contains({line.file, line.line});
		checkExpression(line, known, failed, out);
		if (condition && assigned)
			out.add(line, Warning, L"A single = assigns a value in this condition. Use == to compare values.");
		if (line.command == L"If")
			ifDepth[line.file]++;
		else if (line.command == L"EndIf" && ifDepth[line.file] > 0)
			ifDepth[line.file]--;
		if (line.command == L"Device")
			devices.check(line, ifDepth[line.file] > 0, out);
		if (failed)
			continue;
		if (line.command == L"Stage")
			checkStage(line, out);
		if (line.command == L"VSTPlugin")
			checkPlugin(line, out);
		checkReading(line, decimalComma.contains(line.file), out);
	}
	std::sort(out.findings.begin(), out.findings.end(), order);
	out.findings.erase(std::unique(out.findings.begin(), out.findings.end()), out.findings.end());
	return out.findings;
}

CheckReport check(const CheckRequest& request)
{
	CheckReport report;
	string bytes;
	if (request.file.empty())
	{
		report.readProblem = L"No configuration file was specified.";
		return report;
	}
	if (request.content)
		bytes = *request.content;
	else
	{
		auto read = ConfigurationFileReader::readWithRetryResult(request.file);
		if (read.openError || read.readError)
		{
			report.readProblem = L"The configuration file " + quote(request.file) + L" could not be read.";
			return report;
		}
		bytes = std::move(read.stream).str();
	}
	if (bytes.size() > configfile::kMaximumConfigurationBytes)
	{
		report.readProblem = configfile::configurationSizeProblem(request.file, bytes.size()) + L".";
		return report;
	}
	report.looksLikeConfiguration = looksLikeConfiguration(bytes);
	const bool isRoot = sameFile(request.file, request.root);
	const bool tryRoot = !isRoot && !request.root.empty() && fs::is_regular_file(request.root);
	report.playing = isRoot;
	if (isUtf16(bytes))
	{
		// Only its place matters, not its text.
		report.playing = isRoot || (tryRoot && load(request.root, request.file, {}, 2).reached(request.file));
		report.findings.push_back({Error, request.file, 0, {},
			L"On Windows the engine reads UTF-8 or the system code page and ignores every line of a UTF-16 file. "
			L"Save as UTF-8; > and Out-File in Windows PowerShell 5.1 write UTF-16."});
		return report;
	}
	Devices devices{request, {}};
	bool cutShort = false;
	auto run = [&](unsigned channels) {
		if (tryRoot)
		{
			const auto tree = load(request.root, request.file, bytes, channels);
			cutShort |= tree.cutShort;
			if (tree.reached(request.file))
			{
				report.playing = true;
				return analyze(tree, devices, true);
			}
		}
		const auto alone = load(request.file, request.file, bytes, channels);
		cutShort |= alone.cutShort;
		return analyze(alone, devices, isRoot);
	};
	const auto stereo = run(2);
	const auto wide = run(maxChannels);
	if (cutShort)
	{
		report.readProblem = L"The files include each other so often that the check gave up.";
		return report;
	}
	std::set_intersection(stereo.begin(), stereo.end(), wide.begin(), wide.end(), std::back_inserter(report.findings), order);
	return report;
}
}

bool CheckReport::hasErrors() const
{
	return std::any_of(findings.begin(), findings.end(), [](const Finding& finding) { return finding.severity == Severity::Error; });
}

CheckReport checkConfiguration(const CheckRequest& request)
{
	try
	{
		return check(request);
	}
	catch (const std::exception& error)
	{
		CheckReport report;
		report.readProblem = L"The engine could not finish reading the configuration: " + text::fromUtf8(error.what());
		return report;
	}
	catch (...)
	{
		CheckReport report;
		report.readProblem = L"The engine could not finish reading the configuration.";
		return report;
	}
}

bool looksLikeConfiguration(const std::string& bytes)
{
	return looksLikeConfig(isUtf16(bytes) ? decodeUtf16(bytes) : ConfigurationFileReader::decodeLines(bytes));
}

std::vector<Finding> newFindings(const std::vector<Finding>& before, const std::vector<Finding>& after)
{
	std::map<std::tuple<wstring, wstring, wstring>, size_t> counts;
	for (const auto& finding : before)
		counts[{finding.file, finding.source, finding.message}]++;
	vector<Finding> result;
	for (const auto& finding : after)
	{
		auto& count = counts[{finding.file, finding.source, finding.message}];
		if (count)
			count--;
		else
			result.push_back(finding);
	}
	return result;
}

std::wstring describe(const std::vector<Finding>& findings)
{
	wstring result;
	for (const auto& finding : findings)
	{
		if (!result.empty())
			result += L'\n';
		result += fs::path(finding.file).filename().wstring();
		if (finding.line > 0)
			result += L":" + std::to_wstring(finding.line);
		result += finding.severity == Severity::Error ? L": error: " : L": warning: ";
		result += finding.message;
		if (!finding.source.empty())
			result += L"\n    " + finding.source;
	}
	return result;
}
}
