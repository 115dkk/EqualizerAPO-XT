/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "OutputBuffer.h"
#include <algorithm>

namespace
{
constexpr long stripWidth = 8;

bool silent(float* const* strip, long frames)
{
	for (int channel = 0; channel < stripWidth; ++channel)
		for (long frame = 0; frame < frames; ++frame)
			if (strip[channel][frame] != 0.0f)
				return false;
	return true;
}
}

void voicemeeter::bypassOutput(const VBVMR_T_AUDIOBUFFER& buffer) noexcept
{
	const long channels = (std::min)({128L, buffer.audiobuffer_nbi, buffer.audiobuffer_nbo});
	if (buffer.audiobuffer_nbs <= 0)
		return;
	for (long channel = 0; channel < channels; ++channel)
	{
		const auto* input = buffer.audiobuffer_r[channel];
		auto* output = buffer.audiobuffer_w[channel];
		if (input != nullptr && output != nullptr && input != output)
			std::copy_n(input, buffer.audiobuffer_nbs, output);
	}
}

void voicemeeter::processOutput(VBVMR_T_AUDIOBUFFER& buffer, EngineState& state)
{
	const long channels = (std::min)({128L, buffer.audiobuffer_nbi, buffer.audiobuffer_nbo});
	const long frames = buffer.audiobuffer_nbs;
	for (long i = 0; i < channels / stripWidth; ++i)
	{
		auto** input = &buffer.audiobuffer_r[i * stripWidth];
		auto** output = &buffer.audiobuffer_w[i * stripWidth];
		auto* engine = static_cast<size_t>(i) < state.engines.size() ? state.engines[i].get() : nullptr;
		if (engine != nullptr)
		{
			const bool inputSilent = silent(input, frames);
			auto& idle = state.idleSampleCounts[i];
			// Voicemeeter calls even with no playback. Keep processing until the tail is silent too.
			if (!inputSilent || idle <= 10 * engine->getSampleRate())
			{
				engine->process(output, input, frames);
				idle = inputSilent && silent(output, frames) ? idle + frames : 0;
				continue;
			}
		}
		for (int channel = 0; channel < stripWidth; ++channel)
			std::copy_n(input[channel], frames, output[channel]);
	}
}
