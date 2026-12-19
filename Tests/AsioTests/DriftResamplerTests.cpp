/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

#include "asio/DriftResampler.h"
#include "../TestHarness.h"

namespace
{
	test::HarnessAccess harness;
	using eapo::asio::wasapi::DriftResampler;
	using eapo::asio::wasapi::DriftStep;

	TEST_CASE(DriftResamplerTests, testSineErrorAcrossBlocks)
	{
		DriftResampler resampler;
		resampler.prepare();
		constexpr unsigned frames = 96000;
		constexpr unsigned history = DriftResampler::historyFrames;
		std::vector<double> input(history + frames), output(frames);
		for (unsigned frequency : {1000u, 18000u})
		{
			const double radians = 2.0 * std::numbers::pi * frequency / frames;
			for (unsigned i = 0; i < frames; i++)
				input[history + i] = std::sin(radians * i);
			DriftStep step;
			step.ratio = 1.0 - 18.8e-6;
			unsigned offset = 0;
			for (unsigned i = 0; i < frames; i += 512)
			{
				const unsigned count = std::min(512u, frames - i);
				resampler.process(input.data() + offset, output.data() + i, count, step);
				offset += step.consumed(count);
				step.phase = step.nextPhase(count);
			}
			double peak = 0.0;
			for (unsigned i = history + 1; i < frames; i++)
			{
				const double expected = std::sin(radians * (i * step.ratio - DriftResampler::delayFrames));
				peak = std::max(peak, std::abs(output[i] - expected));
			}
			std::printf("drift resampler %u Hz peak error %.3f dBFS\n", frequency, 20.0 * std::log10((std::max)(peak, 1e-300)));
			harness.expect(peak < 1e-5, "the steady sine's worst sample is below -100 dBFS");
		}
	}

	TEST_CASE(DriftResamplerTests, testIdentityAndImpulseDelay)
	{
		DriftResampler resampler;
		resampler.prepare();
		constexpr unsigned history = DriftResampler::historyFrames;
		constexpr unsigned frames = 512;
		double input[history + frames] = {}, output[frames] = {};
		input[history] = 1.0;
		resampler.process(input, output, frames, {});
		double moment = 0.0;
		for (unsigned i = 0; i < frames; i++)
			moment += i * output[i];
		std::printf("drift resampler impulse %.9f frames\n", moment);
		harness.expect(std::abs(moment - DriftResampler::delayFrames) < 0.01, "the impulse delay is the reported delay");
		for (unsigned i = 0; i < frames; i++)
			input[history + i] = std::sin(1.17 * i);
		resampler.process(input, output, frames, {});
		double peak = 0.0;
		for (unsigned i = 0; i < frames; i++)
			peak = std::max(peak, std::abs(output[i] - input[history + i - DriftResampler::delayFrames]));
		std::printf("drift resampler identity peak %.3g\n", peak);
		harness.expect(peak < 1e-12, "a unity step at zero phase is a pure delay");
	}
}
