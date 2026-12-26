/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The Delay filter's timing (issue #698): whole delays pass samples through
	untouched, a delay between two samples matches the shifted continuous
	signal, and nothing is added to the delay that was asked for.
*/

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "filters/DelayFilter.h"
#include "../TestHarness.h"

namespace
{
test::HarnessAccess harness;

constexpr float kSampleRate = 44100.0f;

using Channels = std::vector<std::vector<double>>;

std::vector<double> noise(size_t count, std::uint32_t seed)
{
	std::vector<double> samples(count);
	for (double& sample : samples)
	{
		seed ^= seed << 13;
		seed ^= seed >> 17;
		seed ^= seed << 5;
		sample = static_cast<double>(seed) / 4294967296.0 - 0.5;
	}
	return samples;
}

// Runs the filter in blocks of `block` frames after preparing it for
// `maxFrames`; a block may be longer than that.
Channels delayed(double delay, bool isMs, Channels input, unsigned block,
	unsigned maxFrames, bool inPlace = false)
{
	DelayFilter filter(delay, isMs);
	filter.initialize(kSampleRate, maxFrames, std::vector<std::wstring>(input.size(), L"L"));
	Channels output(input.size(), std::vector<double>(input.front().size(), 9.0));
	Channels& target = inPlace ? input : output;
	const unsigned frames = static_cast<unsigned>(input.front().size());
	for (unsigned start = 0; start < frames; start += block)
	{
		std::vector<double*> inputs;
		std::vector<double*> outputs;
		for (size_t channel = 0; channel < input.size(); ++channel)
		{
			inputs.push_back(input[channel].data() + start);
			outputs.push_back(target[channel].data() + start);
		}
		filter.process(outputs.data(), inputs.data(), (std::min)(block, frames - start));
	}
	return target;
}

bool sameBits(const std::vector<double>& a, const std::vector<double>& b)
{
	return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](double x, double y) {
		return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y);
	});
}

void expectWhole(double delay, bool isMs, size_t samples)
{
	const Channels input = {noise(3000, 0x1234567U), noise(3000, 0x89abcdeU)};
	const Channels output = delayed(delay, isMs, input, 480, 480);
	for (size_t channel = 0; channel < input.size(); ++channel)
	{
		std::vector<double> expected(samples, 0.0);
		expected.insert(expected.end(), input[channel].begin(), input[channel].end() - static_cast<std::ptrdiff_t>(samples));
		harness.expectTrue(sameBits(output[channel], expected),
			std::to_string(delay) + (isMs ? " ms" : " samples") + " moves the input by "
				+ std::to_string(samples) + " samples and changes no bit");
	}
}

// The largest difference from the sine as it would have been sampled `samples`
// later, once the filter has filled.
double worstSineError(double delay, bool isMs, double samples, double frequency)
{
	const double omega = 2.0 * std::numbers::pi * frequency / kSampleRate;
	Channels input(2, std::vector<double>(8000));
	for (size_t i = 0; i < input[0].size(); ++i)
	{
		input[0][i] = std::sin(omega * static_cast<double>(i));
		input[1][i] = std::cos(omega * static_cast<double>(i));
	}
	const Channels output = delayed(delay, isMs, input, 441, 441);
	double worst = 0.0;
	for (size_t i = static_cast<size_t>(samples) + 64; i < output[0].size(); ++i)
	{
		if (!std::isfinite(output[0][i]) || !std::isfinite(output[1][i]))
			return std::numeric_limits<double>::infinity();
		const double phase = omega * (static_cast<double>(i) - samples);
		worst = (std::max)({worst, std::abs(output[0][i] - std::sin(phase)),
			std::abs(output[1][i] - std::cos(phase))});
	}
	return worst;
}
}

TEST_CASE(DelayFilterTests, testWholeDelaysChangeNoBit)
{
	expectWhole(480.0, false, 480);
	expectWhole(1.0, false, 1);
	expectWhole(31.0, false, 31);
	expectWhole(10.0, true, 441);
	expectWhole(20.0, true, 882);
	// 100 samples written in milliseconds with six digits: 99.9998 samples.
	expectWhole(2.26757, true, 100);
	expectWhole(99.9995, false, 100);
}

TEST_CASE(DelayFilterTests, testDelayBetweenSamplesMatchesTheSignal)
{
	for (double frequency : {100.0, 1000.0, 5000.0, 16000.0, 20000.0})
	{
		const std::string at = " at " + std::to_string(static_cast<int>(frequency)) + " Hz";
		for (double samples : {31.5, 32.01, 100.25, 1234.567, 2000.99})
		{
			harness.expectTrue(worstSineError(samples, false, samples, frequency) < 1.0e-4,
				std::to_string(samples) + " samples is exact to -80 dB" + at);
		}
		// 50.5 ms is 2227.05 samples at 44.1 kHz.
		harness.expectTrue(worstSineError(50.5, true, 2227.05, frequency) < 1.0e-4,
			"50.5 ms is exact to -80 dB" + at);
	}
}

TEST_CASE(DelayFilterTests, testShorterDelaysTradeAccuracyAndNotTime)
{
	// Below 31 samples there is less room to look ahead: the timing stays, the
	// error grows.
	for (double samples : {11.5, 15.3, 24.7})
	{
		harness.expectTrue(worstSineError(samples, false, samples, 5000.0) < 0.012,
			std::to_string(samples) + " samples stays on time at 5 kHz");
		harness.expectTrue(worstSineError(samples, false, samples, 20000.0) < 0.03,
			std::to_string(samples) + " samples stays on time at 20 kHz");
	}
	// Below 11 samples it is rounded, as every delay used to be.
	expectWhole(10.6, false, 11);
	expectWhole(5.4, false, 5);
	expectWhole(0.3, false, 1);
}

TEST_CASE(DelayFilterTests, testDelayDoesNotDependOnTheBlocks)
{
	const Channels input = {noise(5000, 0x2468aceU), noise(5000, 0x13579bdU)};
	const Channels expected = delayed(77.7, false, input, 480, 480);
	const auto expectSame = [&](const Channels& output, const std::string& name) {
		harness.expectTrue(sameBits(output[0], expected[0]) && sameBits(output[1], expected[1]), name);
	};
	expectSame(delayed(77.7, false, input, 1, 480), "one frame at a time gives the same samples");
	expectSame(delayed(77.7, false, input, 479, 480), "uneven blocks give the same samples");
	expectSame(delayed(77.7, false, input, 1000, 480), "blocks above the prepared size give the same samples");
	expectSame(delayed(77.7, false, input, 480, 480, true), "an in-place block gives the same samples");
}

TEST_CASE(DelayFilterTests, testDelayReportsTheNearestWholeSample)
{
	const auto latency = [&](double delay, bool isMs) {
		DelayFilter filter(delay, isMs);
		filter.initialize(kSampleRate, 480, {L"L", L"R"});
		std::vector<unsigned> output(2, 0U);
		filter.reportLatency({7U, 0U}, output);
		harness.expectEqual(output[0], output[1] + 7U, "the delay is added to what the channel already has");
		return output[1];
	};
	harness.expectEqual(latency(480.0, false), 480U, "a whole delay is reported as it is");
	harness.expectEqual(latency(100.25, false), 100U, "100.25 samples is reported as 100");
	harness.expectEqual(latency(31.6, false), 32U, "31.6 samples, all of it in the interpolator, is reported as 32");
	harness.expectEqual(latency(5.4, false), 5U, "a rounded delay is reported as applied");
}
