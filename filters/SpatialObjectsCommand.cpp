/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "filters/SpatialObjectsCommand.h"

#include <cmath>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "filters/NewChannelCommand.h"
#include "parser/NumericText.h"
#include "spatial/VbapTable.h"
#include "text/WideString.h"

namespace
{
	using namespace eapo::spatial;

	std::vector<Speaker> namedLayout(const std::wstring& name)
	{
		const bool five = name == L"5.1" || name == L"5.1.4";
		if (!five && name != L"7.1" && name != L"7.1.4" && name != L"9.1.6")
			return {};
		std::vector<Speaker> speakers{{L"L", -30}, {L"R", 30}, {L"C"}, {L"LFE"}};
		if (five)
			speakers.insert(speakers.end(), {{L"SL", -110}, {L"SR", 110}});
		else
			speakers.insert(speakers.end(), {{L"RL", -150}, {L"RR", 150}, {L"SL", -90}, {L"SR", 90}});
		if (name != L"5.1" && name != L"7.1")
			speakers.insert(speakers.end(), {{L"TFL", -45, 45}, {L"TFR", 45, 45}, {L"TRL", -135, 45}, {L"TRR", 135, 45}});
		if (name == L"9.1.6")
			speakers.insert(speakers.end(), {{L"WL", -60}, {L"WR", 60}, {L"TSL", -90, 45}, {L"TSR", 90, 45}});
		return speakers;
	}

	bool isOption(const std::wstring& key)
	{
		return key == L"lowfrequency" || key == L"gain" || key == L"bed" || key == L"objects";
	}
}

bool SpatialObjectsCommand::parse(const std::wstring& command, const std::wstring& parameters,
	SpatialObjectsCommand& out, std::wstring* error)
{
	if (error)
		error->clear();
	if (command != L"SpatialObjects")
		return false;
	const auto reject = [error](const std::wstring& reason) {
		if (error)
			*error = reason;
		return false;
	};
	SpatialObjectsCommand parsed;
	std::wistringstream input(parameters);
	std::wstring word;
	input >> word;
	const auto mode = text::toLower(word);
	if (mode == L"layout")
	{
		if (!(input >> word))
			return reject(L"Layout needs a name");
		parsed.speakers = namedLayout(word);
		if (parsed.speakers.empty())
			return reject(L"Unknown spatial layout: " + word);
		input >> word;
	}
	else if (mode == L"speakers")
	{
		std::set<std::wstring> names;
		while (input >> word && !isOption(text::toLower(word)))
		{
			const auto name = text::toUpper(word);
			if (!names.insert(name).second)
				return reject(L"Duplicate speaker: " + name);
			const auto problem = NewChannelCommand::validate({name}, {});
			if (!problem.empty())
				return reject(problem);
			std::wstring az, el;
			input >> az >> el;
			const auto azimuth = numeric_text::parseNumber(az);
			const auto elevation = numeric_text::parseNumber(el);
			if (!azimuth || !elevation)
				return reject(L"Invalid speaker angle for " + name + L": " + az + L" " + el);
			parsed.speakers.push_back({name, std::fmod(*azimuth, 360.0), std::fmod(*elevation, 360.0)});
		}
		// Reject impossible geometry here, not in initialize(), where a throw
		// would reject unrelated lines along with the layout.
		try
		{
			const VbapTable check{SpeakerLayout(parsed.speakers)};
		}
		catch (const std::invalid_argument& e)
		{
			return reject(text::fromUtf8(e.what()));
		}
	}
	else
		return reject(L"SpatialObjects requires Layout or Speakers");

	std::set<std::wstring> seen;
	while (input)
	{
		const auto key = text::toLower(word);
		if (!isOption(key))
			return reject(L"Unknown SpatialObjects option: " + word);
		if (!seen.insert(key).second)
			return reject(word + L" given twice");
		std::wstring value;
		input >> value;
		if (key == L"lowfrequency")
		{
			const auto number = numeric_text::parseNumber(value);
			if (!number || *number < 0.0 || *number > 1.0)
				return reject(L"LowFrequency must be in [0, 1]: " + value);
			parsed.lowFrequency = *number;
		}
		else
		{
			std::wstring unit;
			if (text::toLower(value).ends_with(L"db"))
				value.resize(value.size() - 2);
			else if (!(input >> unit) || text::toLower(unit) != L"db")
				return reject(word + L" needs a gain in dB");
			const auto number = numeric_text::parseNumber(value);
			if (!number)
				return reject(L"Invalid gain for " + word + L": " + value);
			if (key == L"gain")
				parsed.gainDb = *number;
			else if (key == L"bed")
				parsed.bedDb = *number;
			else
				parsed.objectsDb = *number;
		}
		input >> word;
	}
	for (double db : {parsed.bedDb, parsed.objectsDb})
		if (!std::isfinite(std::pow(10.0, (parsed.gainDb + db) / 20.0)))
			return reject(L"Combined spatial gain out of range");
	out = std::move(parsed);
	return true;
}
