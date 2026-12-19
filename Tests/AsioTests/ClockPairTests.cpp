/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <cmath>
#include <cstdio>
#include <random>

#include "asio/ClockPair.h"
#include "../TestHarness.h"

namespace
{
	test::HarnessAccess harness;
	using eapo::asio::wasapi::ClockPair;

	TEST_CASE(ClockPairTests, testTwoNoisyClocks)
	{
		constexpr double ratio = 1.0 - 18.8e-6;
		ClockPair clocks;
		clocks.reset(96000);
		std::mt19937 random(658);
		const auto stamp = [&random](double seconds)
		{
			const double noise = (static_cast<double>(random()) / random.max() - 0.5) * 100000.0;
			return static_cast<uint64_t>(std::llround(1e15 + seconds * 1e9 + noise));
		};
		uint64_t played = 0, recorded = 0;
		for (unsigned seconds : {10u, 30u, 60u})
		{
			while (played <= seconds * 96000u)
			{
				clocks.playback(played, stamp(static_cast<double>(played) / 96000.0));
				played += 2048;
			}
			while (recorded <= seconds * 96000.0 * ratio)
			{
				clocks.recorder(recorded, stamp(static_cast<double>(recorded) / (96000.0 * ratio)));
				recorded += 960;
			}
			const double error = std::abs(clocks.ratio() - ratio) * 1e6;
			std::printf("clock pair at %u s: %.6f ppm error\n", seconds, error);
			harness.expect(clocks.valid() && error < (seconds == 10 ? 1.0 : 0.3), "two independently noisy clocks give the recording rate");
		}
	}

	TEST_CASE(ClockPairTests, testBackwardCountersStartANewEpoch)
	{
		ClockPair clocks;
		clocks.reset(48000);
		for (uint64_t i = 0; i <= 150; i++)
		{
			clocks.playback(i * 480, 1000000000 + i * 10000000);
			clocks.recorder(i * 480, 1000000000 + i * 10000000);
		}
		clocks.playback(0, 2510000000);
		clocks.recorder(128, 2510000000);
		harness.expect(!clocks.valid() && !clocks.canPlace(), "a reset needs fresh observations");
		clocks.playback(480, 2520000000);
		clocks.recorder(608, 2520000000);
		harness.expect(clocks.canPlace() && std::abs(clocks.playbackFrameAt(2520000000) - 480.0) < 0.01
			&& std::abs(clocks.recorderFrameAt(2520000000) - 608.0) < 0.01, "the counter origins change with QPC still increasing");
	}

	TEST_CASE(ClockPairTests, testSeedAndBlend)
	{
		ClockPair clocks;
		clocks.reset(96000, true, -18.8);
		for (uint64_t i = 0; i <= 80; i++)
		{
			const uint64_t nanos = 1000000000 + i * 250000000;
			clocks.playback(24000 * i, nanos);
			clocks.recorder(24000 * i + 512, nanos);
			harness.expectEqual(clocks.canPlace(), i != 0, "two playback readings allow landing");
			harness.expectEqual(clocks.valid(), i >= 4, "one full second makes the fit valid");
			const double seedWeight = i <= 40 ? 1.0 : (80.0 - static_cast<double>(i)) / 40.0;
			harness.expect(std::abs(clocks.ratio() - (1.0 - 18.8e-6 * seedWeight)) < 1e-12, "ten seconds seeded then ten blending");
		}
		harness.expect(std::abs(clocks.recorderFrameFor(2000000.0) - 2000512.0) < 1e-7, "the two positions retain their clock offset");
	}
}
