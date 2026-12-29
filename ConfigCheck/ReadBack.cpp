/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ReadBack.h"

#include <cwchar>
#include <cwctype>
#include <iterator>
#include <map>
#include <set>
#include <string_view>
#include <utility>

#include "filters/BiQuadCommand.h"
#include "filters/CopyCommand.h"
#include "filters/DelayCommand.h"
#include "filters/FilterFactoryRegistry.h"
#include "filters/GraphicEQCommand.h"
#include "filters/IIRCommand.h"
#include "filters/LinkwitzTransformCommand.h"
#include "filters/PreampCommand.h"
#include "filters/SendCommand.h"
#include "filters/liveprog/LiveprogCommand.h"
#include "filters/loudnessCorrection/LoudnessCorrectionCommand.h"
#include "parser/NumericText.h"
#include "text/WideString.h"

namespace eapo::configcheck
{
namespace
{
using std::optional;
using std::vector;
using std::wstring;
using std::wstring_view;

// Match the precision of the command writers. In particular, converting a
// coefficient to six significant digits is not evidence of a discarded word.
wstring number(double value)
{
	wchar_t buffer[64] = {};
	std::swprintf(buffer, std::size(buffer), L"%g", value == 0 ? 0.0 : value);
	return buffer;
}

wstring comparisonKey(const wstring& word)
{
	if (const auto value = numeric_text::parseNumber(word))
		return number(*value);
	return word;
}

// Room EQ Wizard uses a non-breaking space both as a separator and
// inside a number. Only a space between digits is a thousands separator.
wstring normalizeSpaces(const wstring& value)
{
	wstring result;
	result.reserve(value.size());
	for (size_t i = 0; i < value.size(); i++)
	{
		if (value[i] != L'\u00a0')
			result += value[i];
		else if (i == 0 || i + 1 == value.size() || !std::iswdigit(value[i - 1]) || !std::iswdigit(value[i + 1]))
			result += L' ';
	}
	return result;
}

bool punctuation(const wstring& word)
{
	return word.find_first_not_of(L",;.") == wstring::npos;
}

bool threeDecimals(const wstring& token)
{
	return token.size() >= 5 && token[token.size() - 4] == L','
		&& token.find_first_not_of(L"0123456789", token.size() - 3) == wstring::npos;
}

// Split attached units and keys too ("Fc100Hz", "-3dB"). Keep a malformed
// number such as 1.234.5 together so it cannot match two different numbers.
vector<wstring> words(const wstring& value)
{
	const auto text = normalizeSpaces(value);
	vector<wstring> result;
	for (size_t i = 0; i < text.size(); )
	{
		const size_t start = i;
		const wchar_t c = text[i++];
		if (std::iswspace(c))
			continue;
		if (std::iswalpha(c))
		{
			while (i < text.size() && std::iswalpha(text[i]))
				i++;
		}
		else if (std::iswdigit(c) || wstring_view(L"+-.,").find(c) != wstring_view::npos)
		{
			while (i < text.size())
			{
				if (std::iswdigit(text[i]) || text[i] == L'.' || text[i] == L',')
					i++;
				else if (text[i] == L'e' || text[i] == L'E')
				{
					i++;
					if (i < text.size() && (text[i] == L'-' || text[i] == L'+'))
						i++;
				}
				else
					break;
			}
		}
		const auto word = text.substr(start, i - start);
		if (!punctuation(word))
			result.push_back(word);
	}
	return result;
}

// GraphicEQ sorts the pairs, and named settings may be in any order. Count
// occurrences rather than using a set: a repeated, ignored value matters.
ReadBack compare(const wstring& command, const vector<wstring>& written, const wstring& reading)
{
	ReadBack result;
	result.reading = command + L": " + reading;
	std::multiset<wstring> remaining;
	for (const auto& word : words(reading))
		remaining.insert(comparisonKey(word));
	for (const auto& word : written)
	{
		const auto found = remaining.find(comparisonKey(word));
		if (found == remaining.end())
			result.lost.push_back(word);
		else
			remaining.erase(found);
	}
	return result;
}

optional<ReadBack> preamp(const wstring& parameters, const ReadBackContext&)
{
	PreampCommand parsed;
	if (!PreampCommand::parse(L"Preamp", parameters, parsed) || !parsed.valid)
		return {};
	auto written = words(parameters);
	for (auto& word : written)
	{
		const auto unit = text::toLower(word);
		if (unit == L"db" || unit == L"dbfs")
			word = L"dB";
	}
	return compare(L"Preamp", written, parsed.serialize());
}

optional<ReadBack> delay(const wstring& parameters, const ReadBackContext& context)
{
	DelayCommand parsed;
	if (!DelayCommand::parse(parameters, parsed))
		return {};
	const auto written = words(text::toLower(parameters));
	auto result = compare(L"Delay", written, parsed.serialize());
	if (!written.empty() && threeDecimals(written.front())
		&& (!parsed.isMs || (!context.decimalComma && written.front().ends_with(L",000") && parsed.delay >= 1)))
		result.notes.push_back(L"The comma in \"" + written.front() + L"\" is a decimal mark. The engine reads \""
			+ result.reading + L"\"; write thousands without separators.");
	return result;
}

optional<ReadBack> loudness(const wstring& parameters, const ReadBackContext&)
{
	LoudnessCorrectionCommand parsed;
	if (!LoudnessCorrectionCommand::parse(L"LoudnessCorrection", parameters, parsed))
		return {};
	return compare(L"LoudnessCorrection", words(parameters), parsed.serialize());
}

optional<ReadBack> linkwitz(const wstring& parameters, const ReadBackContext&)
{
	LinkwitzTransformCommand parsed;
	if (!LinkwitzTransformCommand::parse(L"LinkwitzTransform", parameters, parsed))
		return {};
	return compare(L"LinkwitzTransform", words(parameters), parsed.serialize());
}

optional<ReadBack> liveprog(const wstring& parameters, const ReadBackContext&)
{
	LiveprogCommand parsed;
	if (!LiveprogCommand::parse(L"Liveprog", parameters, parsed))
		return {};
	// The round trip keeps the path as written (re-quoted when it holds
	// spaces) and every key=value pair in order.
	return compare(L"Liveprog", words(parameters), parsed.serialize());
}

optional<ReadBack> graphic(const wstring& parameters, const ReadBackContext&)
{
	GraphicEQCommand parsed;
	parsed.parse(parameters);
	if (!parsed.valid || parsed.nodes.empty())
		return {};
	vector<wstring> written;
	const bool commaSeparates = parameters.find(L'.') != wstring::npos;
	const auto groups = text::split(text::replaceCharacters(parameters, commaSeparates ? L",:=()" : L":=()", L" "), L';', false);
	wstring decimalFrequency;
	size_t numbers = 0;
	bool brokenGroup = false;
	bool withoutLogarithm = false;
	for (const auto& group : groups)
	{
		size_t count = 0;
		for (const auto& word : words(group))
		{
			if (text::toLower(word) == L"hz" || text::toLower(word) == L"db")
				continue;
			if (const auto number = numeric_text::parseNumber(word))
			{
				if (numbers % 2 == 0 && *number <= 0)
					withoutLogarithm = true;
				if (!commaSeparates && numbers % 2 == 0 && threeDecimals(word) && decimalFrequency.empty())
					decimalFrequency = word;
				numbers++;
				count++;
			}
			written.push_back(word);
		}
		// A final semicolon is harmless. In the middle, even an empty
		// group is missing a pair. Without semicolons a flat list is legal.
		if (groups.size() > 1 && count != 2 && (&group != &groups.back() || !text::trim(group).empty()))
			brokenGroup = true;
	}
	auto result = compare(L"GraphicEQ", written, parsed.serialize());
	if (!decimalFrequency.empty())
		result.notes.push_back(L"The comma in the frequency \"" + decimalFrequency.substr(0, 80)
			+ L"\" is a decimal mark. Write thousands without separators.");
	if (brokenGroup)
		result.notes.emplace_back(L"The engine pairs numbers across semicolons. Write two numbers per group, as in \"25 -6; 50 -3\".");
	if (withoutLogarithm)
		result.notes.emplace_back(L"The engine leaves out points at or below 0 Hz. Frequencies must be above 0 Hz.");
	return result;
}

// An assignment is one word. Compare its shape as well as its numbers: the
// writer omits 1* but a bare integer source and a decimal constant are not
// interchangeable. Do not turn the comma in a channel name into a point.
wstring assignmentKey(const wstring& word)
{
	const size_t equals = word.find(L'=');
	if (equals == wstring::npos)
		return word;
	wstring result = word.substr(0, equals + 1);
	bool first = true;
	for (const auto& term : text::split(word.substr(equals + 1), L'+'))
	{
		if (!first)
			result += L'+';
		first = false;
		const size_t star = term.find(L'*');
		if (star == wstring::npos && term != L"0" && term.find(L'.') == wstring::npos)
		{
			result += term;
			continue;
		}
		wstring factor = term.substr(0, star);
		const bool db = text::toLower(factor).ends_with(L"db");
		if (db)
			factor.resize(factor.size() - 2);
		const auto value = numeric_text::parseNumber(factor);
		if (star == wstring::npos || db || value != 1.0)
		{
			result += comparisonKey(factor);
			if (db)
				result += L"dB";
			if (star != wstring::npos)
				result += L'*';
		}
		if (star != wstring::npos)
			result += term.substr(star + 1);
	}
	if (word.ends_with(L'+'))
		result += L'+';
	return result;
}

// The writer adds .0 to numbers without a point. With scientific notation
// that can come after the exponent, so compare the actual parsed factors.
wstring assignmentKey(const Assignment& assignment)
{
	wstring result = assignment.targetChannel + L"=";
	bool first = true;
	for (const auto& term : assignment.sourceSum)
	{
		if (!first)
			result += L'+';
		first = false;
		if (term.channel.empty() || term.isDecibel || term.factor != 1.0)
		{
			result += number(term.factor);
			if (term.isDecibel)
				result += L"dB";
			if (!term.channel.empty())
				result += L'*';
		}
		result += term.channel;
	}
	return result;
}

ReadBack compareAssignments(const vector<wstring>& written, const vector<Assignment>& parsed, const wstring& reading)
{
	ReadBack result;
	result.reading = reading;
	std::multiset<wstring> remaining;
	for (const auto& assignment : parsed)
		remaining.insert(assignmentKey(assignment));
	for (const auto& word : written)
	{
		if (punctuation(word))
			continue;
		const auto found = remaining.find(assignmentKey(word));
		if (found == remaining.end())
			result.lost.push_back(word);
		else
			remaining.erase(found);
	}
	return result;
}

optional<ReadBack> copy(const wstring& parameters, const ReadBackContext&)
{
	const auto parsed = parseCopyAssignments(parameters);
	if (parsed.empty())
		return {};
	return compareAssignments(text::split(parameters, L' '), parsed, L"Copy: " + serializeCopyAssignments(parsed));
}

optional<ReadBack> send(const wstring& parameters, const ReadBackContext&)
{
	SendCommand parsed;
	if (!SendCommand::parse(L"Send", parameters, parsed))
		return {};
	// Options are strict. Only the assignments use the permissive Copy reader.
	vector<wstring> assignments;
	for (const auto& token : text::split(parameters, L' '))
	{
		const size_t pos = token.find(L'=');
		const wstring key = text::toLower(token.substr(0, pos));
		if (pos != wstring::npos && key != L"mode" && key != L"latency" && key != L"compensate")
			assignments.push_back(token);
	}
	return compareAssignments(assignments, parsed.assignments, L"Send: " + parsed.serialize());
}

wstring biquadReading(const BiQuadCommand& parsed, const wstring& type)
{
	const bool shelf = parsed.type == BiQuad::LOW_SHELF || parsed.type == BiQuad::HIGH_SHELF;
	wstring reading = L"ON " + type;
	if (shelf && parsed.isBandwidthOrS)
		reading += L" " + number(parsed.bandwidthOrQOrS * 12) + L" dB";
	reading += L" Fc " + number(parsed.freq) + L" Hz";
	if (shelf || parsed.type == BiQuad::PEAKING)
		reading += L" Gain " + number(parsed.dbGain) + L" dB";
	if (parsed.type == BiQuad::ALL_PASS_1)
		reading += L" Order 1";
	else
	{
		if (!parsed.isBandwidthOrS)
			reading += L" Q " + number(parsed.bandwidthOrQOrS);
		else if (!shelf)
			reading += L" BW Oct " + number(parsed.bandwidthOrQOrS);
		// The cascade port reads "Order N" (and maps a dB/oct slope to an
		// order, which parse normalizes into parsed.order). Echo the order
		// the engine actually builds whenever the line carries one, so an
		// explicit token is never left unread.
		if (parsed.orderWasExplicit || parsed.order != 2)
			reading += L" Order " + std::to_wstring(parsed.order);
	}
	return reading;
}

void compareFrequency(wstring& token, const BiQuadCommand& parsed, bool decimalComma, vector<wstring>& notes)
{
	const size_t point = token.find(L'.');
	const size_t comma = token.find(L',');
	if (point != wstring::npos && comma != wstring::npos)
		notes.push_back(L"The engine reads \"" + token.substr(0, 80) + L"\" as " + number(parsed.freq)
			+ L" Hz. Use just one decimal mark and no thousands separator.");
	else if (token.size() >= 5 && token[token.size() - 4] == L'.' && !decimalComma
		&& token.find_first_of(L"eE") == wstring::npos)
		notes.push_back(L"The point in \"" + token.substr(0, 80) + L"\" separates thousands, so the engine reads "
			+ number(parsed.freq) + L" Hz. Use more or fewer than three decimal places.");
	else if (!numeric_text::parseNumber(token))
		return;
	// getFreq applies the same thousands rule after replacing a decimal comma.
	token = number(parsed.freq);
}

optional<ReadBack> filter(const wstring& parameters, const ReadBackContext& context)
{
	IIRCommand iir;
	if (IIRCommand::parse(L"Filter", parameters, iir))
		return compare(L"Filter", words(parameters), iir.serialize());

	BiQuadCommand parsed;
	wstring error;
	vector<wstring> trace;
	wstring remaining = parameters;
	if (!BiQuadCommand::parse(L"Filter", remaining, parsed, error, &trace))
		return {};

	auto written = words(parameters);
	if (written.size() < 2)
		return {};
	const wstring type = written[1];
	const bool usesGain = parsed.type == BiQuad::PEAKING || parsed.type == BiQuad::LOW_SHELF
		|| parsed.type == BiQuad::HIGH_SHELF;
	vector<wstring> notes;
	bool ignoreZeroGain = false;
	// The first number-in-front-of-dB pair on a cascaded type is the slope
	// the engine maps to the cascade order (BiQuadCommand's slope branch),
	// so its words are consumed, not lost. A later "Gain x dB" keeps the
	// gain handling and its "the engine ignores gain" note.
	bool slopeTaken = false;
	for (size_t i = 2; i < written.size(); i++)
	{
		if (written[i] == L"Fc" && i + 1 < written.size())
			compareFrequency(written[i + 1], parsed, context.decimalComma, notes);
		if (written[i] == L"H" && i + 1 < written.size() && written[i + 1] == L"z")
		{
			written[i] = L"Hz";
			written.erase(written.begin() + i + 1);
		}
		if (!usesGain && written[i] == L"Gain" && i + 2 < written.size()
			&& numeric_text::parseNumber(written[i + 1]) == 0.0 && written[i + 2] == L"dB")
		{
			ignoreZeroGain = true;
			written.erase(written.begin() + i, written.begin() + i + 3);
			i--;
		}
		// Room EQ Wizard records the decay goal next to its Modal filter.
		else if (type == L"Modal" && written[i] == L"T" && i + 4 < written.size()
			&& written[i + 1] == L"60" && written[i + 2] == L"target"
			&& numeric_text::parseNumber(written[i + 3]) && written[i + 4] == L"ms")
		{
			written.erase(written.begin() + i, written.begin() + i + 5);
			i--;
		}
		else if (!slopeTaken && (parsed.type == BiQuad::LOW_PASS || parsed.type == BiQuad::HIGH_PASS
			|| parsed.type == BiQuad::BAND_PASS || parsed.type == BiQuad::NOTCH))
		{
			// The engine's slope grammar is a number directly in front of
			// "dB", attached ("LP 24dB") or space-separated ("LP 24 dB").
			const wstring& token = written[i];
			const bool attached = token.size() > 2
				&& token.compare(token.size() - 2, 2, L"dB") == 0
				&& numeric_text::parseNumber(token.substr(0, token.size() - 2)).has_value();
			const bool spaced = !attached && numeric_text::parseNumber(token).has_value()
				&& i + 1 < written.size() && written[i + 1] == L"dB";
			if (attached)
			{
				written.erase(written.begin() + i);
				slopeTaken = true;
				i--;
			}
			else if (spaced)
			{
				written.erase(written.begin() + i, written.begin() + i + 2);
				slopeTaken = true;
				i--;
			}
		}
	}
	for (const auto& note : trace)
	{
		if (note.starts_with(L"Ignoring ") && !(ignoreZeroGain && note.starts_with(L"Ignoring gain")))
			notes.push_back(L"The engine ignores " + note.substr(9) + L".");
	}
	if (parsed.type == BiQuad::BAND_PASS && parsed.dbGain != 0)
		notes.emplace_back(L"The band-pass filter ignores Gain. Use a separate Preamp line to change the level.");
	auto result = compare(L"Filter", written, biquadReading(parsed, type));
	result.notes = std::move(notes);
	return result;
}

optional<ReadBack> branch(const wstring& parameters, bool otherwise)
{
	ReadBack result;
	result.reading = otherwise ? L"Else:" : L"EndIf:";
	const wstring trailing = text::trim(parameters);
	if (!punctuation(trailing))
	{
		result.lost.push_back(trailing);
		if (otherwise && !trailing.starts_with(L'#'))
			result.notes.emplace_back(L"Else takes no condition. Use ElseIf: followed by the condition.");
	}
	return result;
}

using Reader = optional<ReadBack> (*)(const wstring&, const ReadBackContext&);

// A null reader means there is no forgiving conversion to audit. Keep the
// reason beside each group, so new commands cannot inherit a blanket exemption.
const std::map<wstring, Reader>& readers()
{
	static const std::map<wstring, Reader> table = {
		{L"Filter", filter}, {L"Preamp", preamp}, {L"Delay", delay}, {L"GraphicEQ", graphic},
		{L"Copy", copy}, {L"Send", send}, {L"LoudnessCorrection", loudness},
		{L"LinkwitzTransform", linkwitz}, {L"Liveprog", liveprog},
		{L"Else", [](const wstring& value, const ReadBackContext&) { return branch(value, true); }},
		{L"EndIf", [](const wstring& value, const ReadBackContext&) { return branch(value, false); }},
		// A complete expression, pattern or list of names. Unknown names and
		// stages are checked against the load, not a reformatted string.
		{L"If", nullptr}, {L"ElseIf", nullptr}, {L"Eval", nullptr}, {L"Device", nullptr},
		{L"Channel", nullptr}, {L"NewChannel", nullptr}, {L"Stage", nullptr},
		// The path consumes the remainder. MultiConvolution rejects a partial
		// factor and includes unread mappings in the path it attempts to open.
		{L"Convolution", nullptr}, {L"Include", nullptr}, {L"MultiConvolution", nullptr},
		{L"SubwooferRouting", nullptr}, // Whole profile path or serialized state.
		{L"VSTPlugin", nullptr}, // Opaque state and arbitrary keys. Check the legacy pairs separately.
		// These reject unknown settings or trailing input themselves.
		{L"Dither", nullptr}, {L"Hilbert", nullptr}, {L"Velvet", nullptr}, {L"SpatialObjects", nullptr},
		{L"Contour", nullptr}, {L"TrebleLift", nullptr}, {L"BassShape", nullptr},
		{L"Harmonics", nullptr}, {L"StereoWidth", nullptr}, {L"Compressor", nullptr}, {L"Limiter", nullptr},
	};
	return table;
}
}

ReadBackCoverage readBackCoverage(const std::wstring& canonicalCommand)
{
	const auto it = readers().find(canonicalCommand);
	if (it == readers().end())
		return ReadBackCoverage::Missing;
	return it->second ? ReadBackCoverage::Compared : ReadBackCoverage::NotNeeded;
}

std::optional<ReadBack> readBack(const std::wstring& command, const std::wstring& parameters,
	const ReadBackContext& context)
{
	const auto it = readers().find(FilterFactoryRegistry::canonicalCommand(command));
	if (it == readers().end() || !it->second)
		return {};
	const auto full = it->second(parameters, context);
	if (!full)
		return {};
	// A # is not a comment delimiter to the engine. Assess the intended
	// command without the note, then check whether the note changed it.
	for (size_t pos = parameters.find(L'#'); pos != wstring::npos; pos = parameters.find(L'#', pos + 1))
	{
		if (pos != 0 && !std::iswspace(parameters[pos - 1]))
			continue;
		auto prefix = it->second(parameters.substr(0, pos), context);
		if (!prefix || full->reading != prefix->reading)
		{
			auto result = *full;
			result.notes = {L"The engine uses part of the text after #. Give the comment a line of its own."};
			return result;
		}
		prefix->lost.push_back(parameters.substr(pos));
		return prefix;
	}
	return full;
}
}
