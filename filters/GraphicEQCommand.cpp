/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2015  Jonas Thedering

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
#include "text/WideString.h"
#include "parser/NumericText.h"

#include "GraphicEQCommand.h"
#include "PreampCommand.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <regex>

#include "services/logging/Logging.h"

using std::sort;
using std::wregex;
using std::wsmatch;
using std::wsregex_iterator;
using std::wstring;

void GraphicEQCommand::parse(const wstring& parameters)
{
	static const wregex regexNumber(L"[-+0-9.eE]+");
	nodes.clear();
	valid = true;
	error.clear();

	// The graphiceq_15band regression reference pins this parse. When no period
	// is present the parameter is assumed to use a comma decimal mark and the
	// commas are turned into periods first.
	wstring value = parameters;
	if (value.find(L'.') == wstring::npos)
		value = text::replaceCharacters(value, L",", L".");

	wsregex_iterator end;

	// Consume freq/gain pairs; a trailing unpaired number is dropped. The loop
	// advances only via the body's *it++, so it never increments a past-the-end
	// iterator (combining a for-loop increment with *it++ would step past end on
	// an odd token count — undefined behavior).
	for (wsregex_iterator it(value.begin(), value.end(), regexNumber); it != end; )
	{
		wsmatch freqMatch = *it++;
		if (it == end)
			break;
		wsmatch gainMatch = *it++;
		double freq = numeric_text::parseDouble(freqMatch.str(0));
		double gain = numeric_text::parseDouble(gainMatch.str(0));
		// The curve is drawn over the logarithm of the frequency, which a point at
		// or below 0 Hz does not have. It used to make every gain, and with it the
		// whole output, NaN. Just above 0 Hz the curve would reach the gain of
		// the next point anyway, so leaving the pair out loses nothing.
		if (!std::isfinite(freq) || freq <= 0.0)
		{
			LogFStatic(L"GraphicEQ frequency must be above 0 Hz; ignoring pair %s %s",
				freqMatch.str(0).c_str(), gainMatch.str(0).c_str());
			continue;
		}
		if (!std::isfinite(gain) || gain < PreampCommand::minimumDbGain
			|| gain > PreampCommand::maximumDbGain
			|| !std::isfinite(std::pow(10.0, gain / 20.0)))
		{
			wchar_t range[64] = {};
			swprintf(range, sizeof(range) / sizeof(range[0]), L"%g to %g",
				PreampCommand::minimumDbGain, PreampCommand::maximumDbGain);
			const wstring reason = L"GraphicEQ gain \"" + gainMatch.str(0)
				+ L"\" must be a finite value from " + range + L" dB; no equalizer was applied";
			LogFStatic(L"%s", reason.c_str());
			if (error.empty())
				error = reason;
			valid = false;
			continue;
		}
		FilterNode node(freq, gain);
		nodes.push_back(node);
	}
	sort(nodes.begin(), nodes.end());
}

wstring GraphicEQCommand::serialize() const
{
	// Each freq and gain is formatted with the C "%g" default (six significant
	// digits, trailing zeros stripped), matching QString::arg(double); the two
	// values are separated by a single space, and pairs are joined with "; ".
	wstring result;
	bool first = true;
	for (const FilterNode& node : nodes)
	{
		if (first)
			first = false;
		else
			result += L"; ";

		wchar_t buffer[64];
		swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%g %g", node.freq, node.dbGain);
		result += buffer;
	}
	return result;
}
