/*
    This file is part of Equalizer APO, a system-wide equalizer.
    Copyright (C) 2017  Alexander Walch

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "stdafx.h"

#include "LoudnessCorrectionCommand.h"
#include "parser/NumericText.h"

#include <cstdio>
#include <cstdlib>
#include <regex>

using std::wregex;
using std::wsmatch;
using std::wstring;

wstring LoudnessCorrectionCommand::serialize() const
{
	wstring result = L"State " + std::to_wstring(state ? 1 : 0)
		+ L" ReferenceLevel " + std::to_wstring(static_cast<int>(referenceLevel))
		+ L" ReferenceOffset " + std::to_wstring(static_cast<int>(referenceOffset))
		+ L" Attenuation ";

	wchar_t buffer[32];
	if (attenuation == 0.0f || attenuation == 1.0f)
		swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%.1f", attenuation);
	else
		swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%g", attenuation);
	result += buffer;

	// The optional parameters are always written: a rewritten line then
	// carries its full meaning, and a line without them keeps the defaults.
	auto number = [&buffer](double value) {
		swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%g", value);
		return wstring(buffer);
	};
	result += L" LowShelfFreq " + number(lowShelfFreq);
	result += L" LowShelfSlope " + number(lowShelfSlope);
	result += L" LowShelfGainRatio " + number(lowShelfGainRatio);
	result += L" HighShelfFreq " + number(highShelfFreq);
	result += L" HighShelfSlope " + number(highShelfSlope);
	result += L" HighShelfGainRatio " + number(highShelfGainRatio);
	result += L" SubsonicState " + std::to_wstring(subsonicState ? 1 : 0);
	result += L" SubsonicCutoff " + number(subsonicCutoff);
	result += L" SubsonicOrder " + std::to_wstring(subsonicOrder);
	result += L" SubsonicQ " + number(subsonicQ);

	return result;
}

bool LoudnessCorrectionCommand::parse(const wstring& command, const wstring& parameters, LoudnessCorrectionCommand& out)
{
	// Regexes preserved from FilterParameters::deSerialize. ReferenceLevel and
	// ReferenceOffset only accept integers; Attenuation only accepts values
	// between 0 and 1, with a decimal point or comma like every other command.
	static const wregex regexState(L"\\s*State\\s+(0|1)");
	static const wregex regexReferenceLevel(L"\\s*ReferenceLevel\\s+([-+0-9]+)");
	static const wregex regexReferenceOffset(L"\\s*ReferenceOffset\\s+([-+0-9]+)");
	static const wregex regexAttenuation(L"\\s*Attenuation\\s+((1((\\.|,)0+)?)|(0((\\.|,)[0-9]+)?))");

	if (command != L"LoudnessCorrection")
		return false;

	wsmatch match;
	if (!regex_search(parameters, match, regexState))
		return false;
	out.state = wcstol(match.str(1).c_str(), nullptr, 10) != 0;

	if (!regex_search(parameters, match, regexReferenceLevel))
		return false;
	out.referenceLevel = static_cast<float>(numeric_text::readNumber(match.str(1)).value);

	if (!regex_search(parameters, match, regexReferenceOffset))
		return false;
	out.referenceOffset = static_cast<float>(numeric_text::readNumber(match.str(1)).value);

	if (regex_search(parameters, match, regexAttenuation))
		out.attenuation = static_cast<float>(numeric_text::readNumber(match.str(1)).value);
	else
		out.attenuation = 1.0f;

	// The shelf and subsonic parameters are optional; a missing one keeps the
	// hardcoded default, so old lines keep working unchanged. The number
	// shape is the same as Attenuation's, plus plain integers for the order.
	static const wregex regexLowShelfFreq(L"\\s*LowShelfFreq\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");
	static const wregex regexLowShelfSlope(L"\\s*LowShelfSlope\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");
	static const wregex regexLowShelfGainRatio(L"\\s*LowShelfGainRatio\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");
	static const wregex regexHighShelfFreq(L"\\s*HighShelfFreq\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");
	static const wregex regexHighShelfSlope(L"\\s*HighShelfSlope\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");
	static const wregex regexHighShelfGainRatio(L"\\s*HighShelfGainRatio\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");
	static const wregex regexSubsonicState(L"\\s*SubsonicState\\s+(0|1)");
	static const wregex regexSubsonicCutoff(L"\\s*SubsonicCutoff\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");
	static const wregex regexSubsonicOrder(L"\\s*SubsonicOrder\\s+([0-9]+)");
	static const wregex regexSubsonicQ(L"\\s*SubsonicQ\\s+(([-+0-9]+)((\\.|,)[0-9]+)?)");

	auto readOptional = [&parameters, &match](const wregex& pattern, double* value) {
		if (regex_search(parameters, match, pattern))
			*value = numeric_text::readNumber(match.str(1)).value;
	};
	readOptional(regexLowShelfFreq, &out.lowShelfFreq);
	readOptional(regexLowShelfSlope, &out.lowShelfSlope);
	readOptional(regexLowShelfGainRatio, &out.lowShelfGainRatio);
	readOptional(regexHighShelfFreq, &out.highShelfFreq);
	readOptional(regexHighShelfSlope, &out.highShelfSlope);
	readOptional(regexHighShelfGainRatio, &out.highShelfGainRatio);
	if (regex_search(parameters, match, regexSubsonicState))
		out.subsonicState = wcstol(match.str(1).c_str(), nullptr, 10) != 0;
	readOptional(regexSubsonicCutoff, &out.subsonicCutoff);
	if (regex_search(parameters, match, regexSubsonicOrder))
		out.subsonicOrder = static_cast<int>(wcstol(match.str(1).c_str(), nullptr, 10));
	if (regex_search(parameters, match, regexSubsonicQ))
	{
		out.subsonicQ = numeric_text::readNumber(match.str(1)).value;
		// A non-positive Q is reset below and counts as "not given": the
		// sections then spread Butterworth Q factors like an omitted one.
		out.subsonicQGiven = out.subsonicQ > 0.0;
	}

	// Reject only the values whose output cannot be finite (PR 708 review):
	// a low-shelf gain ratio of 1 divides by zero in lowShelfFor, a shelf
	// slope is the RBJ shelf "S" factor the BiQuad divides by (0 puts a pole
	// on the unit circle, NaNs follow), and a shelf frequency of 0 or below
	// has no prewarped counterpart. Everything else keeps parsing.
	if (out.lowShelfGainRatio >= 1.0 || out.lowShelfSlope <= 0.0
		|| out.highShelfSlope <= 0.0 || out.lowShelfFreq <= 0.0
		|| out.highShelfFreq <= 0.0)
		return false;

	// Keep the cascade within the range the filter allocates for.
	if (out.subsonicOrder < 1)
		out.subsonicOrder = 1;
	if (out.subsonicOrder > 8)
		out.subsonicOrder = 8;
	if (out.subsonicQ <= 0.0)
		out.subsonicQ = 0.7071;

	return true;
}
