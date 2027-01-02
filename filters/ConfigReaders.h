/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "engine/ConfigCommand.h"

struct DitherCommand;

namespace config
{
	void defineDeviceConstants(FilterEngine& engine);
	void defineExpressions(FilterEngine& engine);
	void defineStageConstant(FilterEngine& engine);
	FilterVector finishDither(const FilterEngine& engine, const DitherCommand& request);

	LineOutcome readDevice(ConfigLine& line);
	LineOutcome readIf(ConfigLine& line);
	LineOutcome readExpression(ConfigLine& line);
	LineOutcome readInclude(ConfigLine& line);
	LineOutcome readStage(ConfigLine& line);
	LineOutcome readChannel(ChannelLine& line);
	LineOutcome readIIR(ConfigLine& line);
	LineOutcome readBiQuad(ConfigLine& line);
	LineOutcome readPreamp(ConfigLine& line);
	LineOutcome readDelay(ConfigLine& line);
	LineOutcome readCopy(ChannelLine& line);
	LineOutcome readSubwooferRouting(ConfigLine& line);
	LineOutcome readConvolution(ConfigLine& line);
	LineOutcome readMultiConvolution(ChannelLine& line);
	LineOutcome readHilbert(ConfigLine& line);
	LineOutcome readVelvet(ConfigLine& line);
	LineOutcome readGraphicEQ(ConfigLine& line);
	LineOutcome readVSTPlugin(ConfigLine& line);
	LineOutcome readLoudnessCorrection(ConfigLine& line);
	LineOutcome readNewChannel(ChannelLine& line);
	LineOutcome readSend(ConfigLine& line);
	LineOutcome readDither(ConfigLine& line);
	LineOutcome readSpatialObjects(ChannelLine& line);
	LineOutcome readDynamics(ConfigLine& line);
	LineOutcome readEffect(ConfigLine& line);

#ifdef _WIN32
	// The Editor's round trip needs a description even for a missing binary.
	LineOutcome describeVSTPlugin(const std::wstring& command, const std::wstring& parameters);
#endif
}
