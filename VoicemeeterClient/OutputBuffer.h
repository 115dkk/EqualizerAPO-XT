/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <memory>
#include <vector>
#include "engine/FilterEngine.h"
#include "VoicemeeterRemote.h"

namespace voicemeeter
{
struct EngineState
{
	std::vector<std::unique_ptr<FilterEngine>> engines;
	// The stream format completes each strip's device identity at initialization.
	std::vector<EngineSetup> engineSetups;
	std::vector<int> idleSampleCounts;
};

void processOutput(VBVMR_T_AUDIOBUFFER& buffer, EngineState& state);
void bypassOutput(const VBVMR_T_AUDIOBUFFER& buffer) noexcept;
}
