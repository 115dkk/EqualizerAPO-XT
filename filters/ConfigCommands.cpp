/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "ConfigCommands.h"
#include "ConfigReaders.h"
#include "engine/FilterEngine.h"

#include <string_view>

using std::wstring;
using std::wstring_view;

namespace config
{
namespace
{
constexpr wstring_view device[] = {L"Device"};
constexpr wstring_view condition[] = {L"If", L"ElseIf", L"Else", L"EndIf"};
constexpr wstring_view expression[] = {L"Eval"};
constexpr wstring_view include[] = {L"Include"};
constexpr wstring_view stage[] = {L"Stage"};
constexpr wstring_view channel[] = {L"Channel"};
constexpr wstring_view filter[] = {L"Filter"};
constexpr wstring_view preamp[] = {L"Preamp"};
constexpr wstring_view delay[] = {L"Delay"};
constexpr wstring_view copy[] = {L"Copy"};
constexpr wstring_view subwooferRouting[] = {L"SubwooferRouting"};
constexpr wstring_view convolution[] = {L"Convolution"};
constexpr wstring_view multiConvolution[] = {L"MultiConvolution"};
constexpr wstring_view hilbert[] = {L"Hilbert"};
constexpr wstring_view velvet[] = {L"Velvet"};
constexpr wstring_view graphicEQ[] = {L"GraphicEQ"};
constexpr wstring_view vstPlugin[] = {L"VSTPlugin"};
constexpr wstring_view loudnessCorrection[] = {L"LoudnessCorrection"};
constexpr wstring_view newChannel[] = {L"NewChannel"};
constexpr wstring_view send[] = {L"Send"};
constexpr wstring_view dither[] = {L"Dither"};
constexpr wstring_view spatialObjects[] = {L"SpatialObjects"};
constexpr wstring_view dynamics[] = {L"Compressor", L"Limiter"};
constexpr wstring_view effects[] = {L"Contour", L"BassShape", L"TrebleLift", L"Harmonics", L"StereoWidth"};

template<const auto& keywords, auto read>
constexpr ConfigCommand channelCommand()
{
	return {keywords, ConfigGateBoundary::Stage, [](ConfigLine& line) {
		if (line.command != keywords[0])
			return LineOutcome::notMine();
		ChannelLine input{line.file, line.command, line.parameters, line.engine.deviceChannelNames(),
			line.engine.loadingChannelNames(), &line.engine};
		return read(input);
	}, read};
}

// Control commands must see a line before their own gate can stop it.
// Expression can rewrite parameters even when another reader takes the line.
// Channel selection precedes processing. Both IIR and BiQuad read "Filter":
// IIR must run immediately before BiQuad, which consumes the remaining forms.
using Gate = ConfigGateBoundary;
constexpr ConfigCommand commands[] = {
	{device, Gate::None, readDevice},
	{condition, Gate::Device, readIf},
	{expression, Gate::If, readExpression},
	{include, Gate::If, readInclude},
	{stage, Gate::If, readStage},
	channelCommand<channel, readChannel>(),
	{filter, Gate::Stage, readIIR},
	{filter, Gate::Stage, readBiQuad},
	{preamp, Gate::Stage, readPreamp},
	{delay, Gate::Stage, readDelay},
	channelCommand<copy, readCopy>(),
	{subwooferRouting, Gate::Stage, readSubwooferRouting},
	{convolution, Gate::Stage, readConvolution},
	channelCommand<multiConvolution, readMultiConvolution>(),
	{hilbert, Gate::Stage, readHilbert},
	{velvet, Gate::Stage, readVelvet},
	{graphicEQ, Gate::Stage, readGraphicEQ},
	{vstPlugin, Gate::Stage, readVSTPlugin},
	{loudnessCorrection, Gate::Stage, readLoudnessCorrection},
	channelCommand<newChannel, readNewChannel>(),
	{send, Gate::Stage, readSend},
	{dither, Gate::Stage, readDither},
	channelCommand<spatialObjects, readSpatialObjects>(),
	{dynamics, Gate::Stage, readDynamics},
	{effects, Gate::Stage, readEffect}
};
}

std::span<const ConfigCommand> configCommands()
{
	return commands;
}

const std::set<wstring>& knownConfigCommands()
{
	static const auto keywords = [] {
		std::set<wstring> result;
		for (const ConfigCommand& command : commands)
			for (wstring_view keyword : command.keywords)
				result.emplace(keyword);
		return result;
	}();
	return keywords;
}

wstring canonicalCommand(const wstring& key)
{
	const size_t first = key.find_first_not_of(L" \t");
	if (first == wstring::npos)
		return {};
	const size_t last = key.find_last_not_of(L" \t");
	const wstring trimmedKey = key.substr(first, last - first + 1);

	// BiQuad and IIR match by prefix, so both "Filter 1" and "Filter1" work.
	// Every other reader compares the whole key. Reading just the first token
	// would let the Editor rewrite inert "Channel 2:" into an active "Channel:".
	if (trimmedKey.starts_with(filter[0]))
		return wstring(filter[0]);
	if (!knownConfigCommands().contains(trimmedKey))
		return {};
	return trimmedKey;
}
}
