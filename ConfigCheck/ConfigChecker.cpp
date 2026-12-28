/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ConfigChecker.h"
#include "ReadBack.h"

#include <algorithm>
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
#include "filters/FilterFactoryRegistry.h"
#include "filters/MultiConvolutionCommand.h"
#include "filters/SendCommand.h"
#include "filters/VSTPluginCommand.h"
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

constexpr unsigned allPositions = 0x3ffff;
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
		{L"gain", L"Preamp:"}, {L"volume", L"Preamp:"}, {L"compressor", L""}, {L"limiter", L""},
		{L"reverb", L"Convolution:"}, {L"echo", L""}, {L"balance", L"Copy:"}, {L"mute", L"Copy: L=0 R=0"},
		{L"crossfeed", L"Copy:"}, {L"bass", L"BassShape:"}, {L"treble", L"TrebleLift:"},
		{L"equalizer", L"GraphicEQ:"},
	};
	const auto found = spellings.find(text::toLower(word));
	if (found == spellings.end())
		return {};
	const wstring known = closest(word, FilterFactoryRegistry::knownConfigCommands(), 0);
	if (!known.empty())
		return L"The engine ignores this line. Write " + quote(known + L":") + L" instead.";
	wstring message = L"XT has no command called " + quote(word) + L".";
	if (!found->second.empty())
		message += L" Use " + quote(found->second) + L" instead.";
	return message;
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
	const auto& commands = FilterFactoryRegistry::knownConfigCommands();
	if (colon == wstring::npos)
	{
		const auto known = closest(word, commands, 0);
		// Many commands are everyday words, and a note may begin with one.
		const wstring rest = line.substr(word.size());
		const bool used = text::trim(rest).empty() || rest.find_first_of(L"0123456789=") != wstring::npos;
		if (!known.empty() && used)
			return L"The colon is missing. Write " + quote(known + L":") + L" even when there are no parameters.";
	}
	if (text::toLower(word) != L"equalizer" || line.find_first_of(L"0123456789") != wstring::npos)
	{
		const auto message = otherCommand(word);
		if (!message.empty())
			return message;
	}
	if (colon == wstring::npos)
		return {};
	const auto known = closest(key, commands, key.size() < 5 ? 1 : 2);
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
		if (colon != wstring::npos && !FilterFactoryRegistry::canonicalCommand(line.substr(0, colon)).empty())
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
	setup.channelMask = channels == 2 ? ChannelLayout::getDefaultChannelMask(2) : allPositions;
	setup.maxFrameCount = 64;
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

void engineError(const ConfigLoadTraceEntry& entry, Diagnostics& out)
{
	if (text::trim(entry.source).starts_with(L'#'))
		return;
	if (entry.kind == Kind::ParseError)
	{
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
		if (entry.text.starts_with(L"Copy source channel ") && entry.text.ends_with(L" does not exist here"))
			out.missing(entry, message);
		else
			out.add(entry, Error, message);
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
		out.add(entry, Error, message);
	}
}

bool hasDecimalComma(const wstring& value)
{
	for (size_t i = 1; i + 1 < value.size(); i++)
		if (value[i] == L',' && std::iswdigit(value[i - 1]) && std::iswdigit(value[i + 1]))
			return true;
	return false;
}

void checkReading(const ConfigLineFacts& line, bool decimalComma, Diagnostics& out)
{
	if (line.command.starts_with(L"Filter"))
	{
		const auto suffix = text::trim(line.command.substr(6));
		if (!suffix.empty() && !digits(suffix))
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
		out.add(line, Warning, L"A # starts a comment only at the start of a line. This line works, but on others the text after # becomes "
			L"part of a name or a path. Give the comment a line of its own.");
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
	static const auto positions = ChannelLayout::getChannelNames(18, allPositions);
	if (upper != name && ChannelLayout::getChannelIndex(upper, positions, true) >= 0)
		return upper;
	return {};
}

void checkSelection(const ConfigLineFacts& line, Diagnostics& out)
{
	ChannelCommand selector;
	ChannelCommand::parse(line.command, line.parameters, selector);
	// Use the union for this sentence so it stays the same for both loads.
	static const auto positions = ChannelLayout::getChannelNames(maxChannels, allPositions);
	// A virtual channel can occupy slot 129 in the synthetic wide load.
	// Numeric selectors refer to device positions for this check.
	const auto selects = [&](const wstring& word) {
		return word == L"ALL" || ChannelLayout::getChannelIndex(word, digits(word) ? positions : *line.channelNames, true) >= 0;
	};
	const bool none = std::none_of(selector.channels.begin(), selector.channels.end(), selects)
		&& ChannelCommand::selectedIndices(selector.channels, positions).empty();
	for (const auto& word : selector.channels)
	{
		if (selects(word))
			continue;
		const auto differentCase = std::find_if(line.channelNames->begin(), line.channelNames->end(), [&](const auto& name) {
			return text::toUpper(name) == word;
		});
		wstring message = quote(word) + L" names no channel here.";
		const auto suggestion = likelyChannel(word);
		if (differentCase != line.channelNames->end())
			message = L"Channel reads names in capitals, so it cannot select " + quote(*differentCase) + L". Create it as " + quote(word) + L".";
		else if (!suggestion.empty())
			message += L" Did you mean " + quote(suggestion) + L"?";
		if (none)
			message += L" No channel is selected, so the filters below do nothing.";
		if (digits(word) || differentCase != line.channelNames->end())
			out.add(line, Error, message);
		else
			out.missing(line, message);
	}
}

void checkTarget(const ConfigLineFacts& line, const wstring& target, const set<wstring>& later, Diagnostics& out)
{
	if (ChannelLayout::resolveTarget(target, *line.channelNames).index >= 0 || later.contains(target))
		return;
	const auto suggestion = likelyChannel(target);
	if (!suggestion.empty())
		out.add(line, Warning, quote(target) + L" creates a new virtual channel that nothing plays. Did you mean " + quote(suggestion) + L"?");
}

void checkRouting(const ConfigLineFacts& line, const set<wstring>& later, Diagnostics& out)
{
	if (line.command == L"Channel")
		checkSelection(line, out);
	else if (line.command == L"Copy")
	{
		for (const auto& assignment : parseCopyAssignments(line.parameters))
		{
			const auto& target = assignment.targetChannel;
			checkTarget(line, target, later, out);
			for (const auto& term : assignment.sourceSum)
			{
				if (term.channel.empty() && (term.factor != 0 || term.isDecibel))
				{
					const wstring value = serializeCopyAssignments({{target, {term}}});
					out.add(line, Warning, quote(value) + L" writes a constant (a DC offset). To scale the channel write "
						+ quote(value + L"*" + target) + L".");
				}
			}
		}
	}
	else if (line.command == L"MultiConvolution")
	{
		MultiConvolutionCommand command;
		if (MultiConvolutionCommand::parse(line.command, line.parameters, command))
			for (const auto& mapping : command.mappings)
				checkTarget(line, mapping.targetChannel, later, out);
	}
	else if (line.command == L"Send")
	{
		SendCommand command;
		if (SendCommand::parse(line.command, line.parameters, command))
		{
			for (const auto& assignment : command.assignments)
			{
				for (const auto& term : assignment.sourceSum)
					if (ChannelLayout::getChannelIndex(term.channel, *line.channelNames, true) < 0)
						out.missing(line, L"Send source channel " + quote(term.channel) + L" does not exist here.");
			}
		}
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

void checkExpression(const ConfigLineFacts& line, const set<wstring>& known, Diagnostics& out)
{
	for (const auto& name : line.unsetVariables)
	{
		wstring message = quote(name) + L" has no value here and compares as false.";
		const auto suggestion = closest(name, known, name.size() < 5 ? 1 : 2);
		if (!suggestion.empty() && suggestion != name)
			message += L" Did you mean " + quote(suggestion) + L"?";
		out.missing(line, message);
	}
	const auto count = std::count(line.source.begin(), line.source.end(), L'`');
	if (count % 2 != 0)
		out.add(line, Error, L"An unmatched backtick leaves an expression unfinished. Put a backtick on each side.");
	if (count && (line.command == L"If" || line.command == L"ElseIf" || line.command == L"Device"))
		out.add(line, Error, L"Backticks are not replaced in " + quote(line.command) + L". Write the expression or device pattern without backticks.");
}

struct Devices
{
	const CheckRequest& request;
	std::optional<vector<wstring>> names;

	void check(const ConfigLineFacts& line, Diagnostics& out)
	{
		const auto parsed = DeviceCommand::fromPattern(line.parameters);
		if (parsed.patterns.empty())
			out.add(line, Error, L"An empty Device pattern matches nothing, so the lines below are skipped. Use \"Device: all\" for all devices.");
		else if (line.parameters.find(L'"') != wstring::npos)
			out.add(line, Error, L"Device compares quotes literally. Remove the quotes around the pattern.");
		else if (line.parameters.find(L"# ") != wstring::npos || line.parameters.ends_with(L'#'))
			out.add(line, Error, L"Device treats the trailing # and comment as part of the pattern, so it will not match. Put the comment on its own line.");
		else if (request.deviceStrings && !parsed.matches(L""))
		{
			if (!names)
				names = request.deviceStrings();
			if (std::any_of(names->begin(), names->end(), [&](const auto& name) { return parsed.matches(name); }))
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
	if (!parsed.valid || parsed.hasBusContract)
		return;
	const auto words = text::splitQuoted(line.parameters, L' ');
	if (words.size() % 2 != 0)
		out.add(line, Error, L"The last VSTPlugin word has no value. Write a value after each key.");
	for (size_t i = 0; i + 1 < words.size(); i += 2)
	{
		if (words[i] == L"InputChannels" || words[i] == L"OutputChannels")
			out.add(line, Error, quote(words[i]) + L" does not route channels without Input and Output. Specify both bus layouts.");
		if (words[i] == L"StereoInput" && words[i + 1] != L"0" && words[i + 1] != L"1")
			out.add(line, Error, L"Use \"StereoInput 1\" for stereo input or \"StereoInput 0\" to turn it off.");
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
	for (const auto& error : trace.errors)
		if (files.contains(error.file))
			engineError(error, out);

	set<wstring> decimalComma;
	set<wstring> later;
	for (auto it = trace.lines.rbegin(); it != trace.lines.rend(); it++)
	{
		if (files.contains(it->file))
		{
			if (it->command.starts_with(L"Filter") && hasDecimalComma(it->parameters))
				decimalComma.insert(it->file);
			if (it->outcome != Outcome::Malformed)
				checkRouting(*it, later, out);
		}
		rememberNames(*it, later);
	}

	set<wstring> known = {L"inputChannelCount", L"outputChannelCount", L"sampleRate", L"deviceName",
		L"connectionName", L"deviceGuid", L"stage", L"pi", L"e"};
	std::map<wstring, int> notes;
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
		checkExpression(line, known, out);
		if (condition && assigned)
			out.add(line, Warning, L"A single = assigns a value in this condition. Use == to compare values.");
		if (line.command == L"Device")
			devices.check(line, out);
		if (line.command == L"Stage" && text::trim(line.parameters).empty())
			out.add(line, Error, L"An empty Stage matches nothing, so the lines below are skipped. Specify pre-mix, post-mix or capture.");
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
			L"The engine reads UTF-8 or the system code page and ignores every line of a UTF-16 file. "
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
