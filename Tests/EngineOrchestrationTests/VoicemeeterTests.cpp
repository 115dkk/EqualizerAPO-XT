/*
	This file is part of EqualizerAPO-XT.
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "EngineOrchestrationTestSupport.h"

#include <array>
#include <vector>

#include "VoicemeeterClient/OutputBuffer.h"

TEST_CASE(EngineOrchestrationTests, testVoicemeeterStripsIdleWakeAndFailureBypass)
{
	voicemeeter::EngineState state;
	state.engines.resize(2);
	state.engines[1] = std::make_unique<FilterEngine>();
	initializeEngine(*state.engines[1], 48000, 8, 2,
		writeConfig(harness, L"voicemeeter.txt", "Preamp: -6.0206 dB\n"));
	state.idleSampleCounts = {0, 480000};

	VBVMR_T_AUDIOBUFFER buffer{};
	buffer.audiobuffer_nbi = 18;
	buffer.audiobuffer_nbo = 17;
	buffer.audiobuffer_nbs = 2;
	std::vector<std::array<float, 2>> input(18), output(18);
	for (size_t i = 0; i < input.size(); ++i)
	{
		buffer.audiobuffer_r[i] = input[i].data();
		buffer.audiobuffer_w[i] = output[i].data();
	}
	buffer.audiobuffer_r[7][0] = 0.25f;
	buffer.audiobuffer_r[16][0] = buffer.audiobuffer_r[17][0] = 0.75f;
	voicemeeter::processOutput(buffer, state);
	harness.expectEqual(state.idleSampleCounts[1], 480002, "process through exactly ten seconds of silence");
	buffer.audiobuffer_w[8][0] = 1;
	voicemeeter::processOutput(buffer, state);
	harness.expectEqual(state.idleSampleCounts[1], 480002, "silent strip stops processing after ten seconds");
	harness.expectTrue(output[8][0] == 0, "idle strip copies silence");
	buffer.audiobuffer_r[15][1] = 1;
	voicemeeter::processOutput(buffer, state);
	harness.expectTrue(output[7][0] == 0.25f && output[15][1] > 0.499f && output[15][1] < 0.501f,
		"only the second strip wakes and applies gain, including its last sample");
	harness.expectEqual(state.idleSampleCounts[1], 0, "audio restarts the idle clock");
	harness.expectTrue(output[16][0] == 0, "incomplete strip is not processed");
	voicemeeter::bypassOutput(buffer);
	harness.expectTrue(output[15][1] == 1 && output[16][0] == 0.75f && output[17][0] == 0,
		"failure replaces processed samples and copies partial strips up to the output count");
}
