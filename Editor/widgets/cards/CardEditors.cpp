/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "CardEditors.h"
#include "CardCreators.h"

namespace CardEditors
{
namespace
{
constexpr Entry cards[] = {
	{ "BassShape", createEffect },
	{ "Channel", createChannel },
	{ "Compressor", createEffect },
	{ "Contour", createEffect },
	{ "Convolution", createConvolution },
	{ "Delay", createDelay, true },
	{ "Device", createDevice },
	{ "Dither", createDither },
	{ "Filter", createFilter, false, acceptsFilterLine },
	{ "GraphicEQ", createGraphicEQ },
	{ "Harmonics", createEffect },
	{ "Hilbert", createHilbert },
	{ "Include", createInclude },
	{ "Limiter", createEffect },
	{ "MultiConvolution", createMultiConvolution },
	{ "NewChannel", createNewChannel },
	{ "Preamp", createPreamp, true },
	{ "Send", createSend },
	{ "SpatialObjects", createSpatialObjects },
	{ "Stage", createStage },
	{ "StereoWidth", createEffect },
	{ "SubwooferRouting", createSubwooferRouting },
	{ "TrebleLift", createEffect },
	{ "VSTPlugin", createVSTPlugin },
	{ "Velvet", createVelvet },
};
}

std::span<const Entry> entries()
{
	return cards;
}
}
