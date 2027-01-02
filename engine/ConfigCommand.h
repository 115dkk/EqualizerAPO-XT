/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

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

#pragma once

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "IFilter.h"
#include "ConfigLoadTrace.h"

class FilterEngine;

// How far through the ordered control commands a line may travel. The
// engine checks the load session's gates at each boundary and records one
// SkippedLine when the next boundary is closed (audit #467 TD-45).
enum class ConfigGateBoundary
{
	None,
	Device,
	If,
	Stage
};

enum class ConfigGateKind
{
	Device,
	If,
	Stage
};

struct LineOutcome
{
	enum class Kind
	{
		NotMine,
		Consumed,
		Malformed,
		Produced
	};

	Kind kind = Kind::NotMine;
	ConfigRefusal refusal = ConfigRefusal::Other;
	std::wstring reason;
	FilterVector filters;

	static LineOutcome notMine()
	{
		return {};
	}

	static LineOutcome consumed(ConfigRefusal refusal = ConfigRefusal::Other)
	{
		LineOutcome outcome;
		outcome.kind = Kind::Consumed;
		outcome.refusal = refusal;
		return outcome;
	}

	static LineOutcome malformed(std::wstring reason, ConfigRefusal refusal = ConfigRefusal::Other)
	{
		LineOutcome outcome;
		outcome.kind = Kind::Malformed;
		outcome.refusal = refusal;
		outcome.reason = std::move(reason);
		return outcome;
	}

	static LineOutcome produced(FilterVector filters, ConfigRefusal refusal = ConfigRefusal::Other)
	{
		LineOutcome outcome;
		outcome.kind = Kind::Produced;
		outcome.refusal = refusal;
		outcome.filters = std::move(filters);
		return outcome;
	}
};

struct ConfigLine
{
	FilterEngine& engine;
	const std::wstring& file;
	std::wstring& command;
	std::wstring& parameters;
};

struct ChannelLine
{
	const std::wstring& file;
	const std::wstring& command;
	const std::wstring& parameters;
	const std::vector<std::wstring>& device;
	const std::vector<std::wstring>& names;
	FilterEngine* engine = nullptr;
	bool selectsAll = false;
};

struct ConfigCommand
{
	std::span<const std::wstring_view> keywords;
	ConfigGateBoundary gate = ConfigGateBoundary::Stage;
	// Only NotMine continues dispatch. A reader can rewrite parameters for
	// later readers even when it does not claim the line.
	LineOutcome (*read)(ConfigLine& line);
	LineOutcome (*readChannels)(ChannelLine& line) = nullptr;
};
