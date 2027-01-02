/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <numeric>
#include <random>
#include <vector>

#include "dsp/IrRateConversion.h"
#include "filters/IrCache.h"
#include "../TestHarness.h"

namespace
{
	test::HarnessAccess harness;
	using Channel = std::vector<double>;
	using Kind = IrConversionKind;
	constexpr double tau = 2 * std::numbers::pi;

	Channel impulse(unsigned length, unsigned position)
	{
		Channel x(length);
		x[position] = 1;
		return x;
	}

	IrConversionResult check(const std::vector<Channel>& input, Kind kind, unsigned delay,
		double source = 44100, double target = 48000)
	{
		const unsigned frames = static_cast<unsigned>(input.front().size());
		const auto verdict = classifyIrRateConversion(input, frames, source, target);
		auto result = convertIrRate(input, frames, source, target);
		harness.expect(result.verdict.kind == kind, "conversion selects the expected method for the file");
		harness.expectEqual(result.verdict.addedDelayFrames, delay, "delay in device frames");
		harness.expect(verdict.kind == result.verdict.kind && verdict.addedDelayFrames == result.verdict.addedDelayFrames,
			"classification without output agrees with conversion");
		harness.require(result.channels.size() == input.size() && result.frames > 0, "all channels convert");
		for (const auto& y : result.channels)
			harness.require(y.size() == result.frames, "every channel has the declared length");
		return result;
	}

	void checkPeakAndSum(const Channel& y, size_t peak)
	{
		size_t maximum = 0;
		for (size_t i = 1; i < y.size(); ++i)
			if (y[i] > y[maximum])
				maximum = i;
		harness.expectEqual(maximum, peak,
			"an impulse peaks at its device-rate position");
		harness.expectNear(std::accumulate(y.begin(), y.end(), 0.0), 1, 1e-6, "an impulse keeps unity DC gain");
	}

	TEST_CASE(IrRateConversionTests, bothTermsOfTheReducedRateRatioAreBounded)
	{
		const std::vector<Channel> input{impulse(64, 0)};
		const auto converted = convertIrRate(input, 64, 768000, 44100);
		harness.expect(converted.frames == 4 && converted.channels.size() == 1, "147/2560 converts a 768 kHz impulse");
		harness.require(!irRateConversionSupported(4800012, 44100), "reject 525/57143 before building a kernel");
		harness.expect(convertIrRate(input, 64, 4800012, 44100).channels.empty(), "unsupported downsampling produces no samples");
	}

	TEST_CASE(IrRateConversionTests, failedCacheConversionKeepsTheExceptionText)
	{
		IrCacheEntry entry;
		entry.sourceSampleRate = 44100;
		entry.channels = 1;
		entry.frames = 2;
		entry.buffers = {{1.0}};
		const auto problem = entry.convertTo(48000, JudgedPath{});
		harness.expect(problem.find(L"IR channel is shorter than declared") != std::wstring::npos,
			"the cache reports why rate conversion failed");
	}

	TEST_CASE(IrRateConversionTests, onlyDifferingWholeRatesWithAtMost4096PhasesConvert)
	{
		harness.expect(irRateConversionSupported(44100, 48000), "44.1 to 48");
		harness.expect(irRateConversionSupported(48000, 44100), "48 to 44.1");
		harness.expect(irRateConversionSupported(44100, 96000), "44.1 to 96");
		harness.expect(irRateConversionSupported(192000, 44100), "192 to 44.1");
		harness.expect(irRateConversionSupported(4093, 4096), "4096 phases are allowed");
		harness.expect(!irRateConversionSupported(44100, 44100), "equal rates need no conversion");
		harness.expect(!irRateConversionSupported(44100, 44101), "a one Hz difference does not convert");
		harness.expect(!irRateConversionSupported(44100, 44102), "too many phases");
		harness.expect(!irRateConversionSupported(44100.5, 48000), "fractional source");
		harness.expect(!irRateConversionSupported(44100, 48000.5), "fractional target");
		harness.expect(!irRateConversionSupported(0, 48000), "zero source");
		harness.expect(!irRateConversionSupported(44100, -1), "negative target");
		harness.expect(!irRateConversionSupported(44100, std::numeric_limits<double>::infinity()), "infinite target");
		harness.expect(!irRateConversionSupported(std::numeric_limits<double>::quiet_NaN(), 48000), "NaN source");
	}

	TEST_CASE(IrRateConversionTests, aQuietStartKeepsTheArrivalTimeAndGain)
	{
		const auto result = check({impulse(512, 200)}, Kind::Centred, 0);
		harness.expectEqual(result.frames, (511u * 160 + 17028) / 147 + 1, "the last prototype tap is included");
		checkPeakAndSum(result.channels.front(), 218);
	}

	TEST_CASE(IrRateConversionTests, anImpulseAtZeroStaysAtZeroInBothDirections)
	{
		for (bool down : {false, true})
		{
			const auto result = check({impulse(64, 0), Channel(64)}, Kind::MinimumPhase, 0,
				down ? 48000 : 44100, down ? 44100 : 48000);
			harness.expectEqual(result.frames, down ? 59u : 70u, "duration rounds up");
			const auto& y = result.channels.front();
			harness.expectNear(y[0], 1, 1e-9, "sample zero has unity gain");
			harness.expect(std::all_of(y.begin() + 1, y.end(), [](double v) { return std::abs(v) < 1e-9; }),
				"the converted unit impulse has no tail");
			harness.expect(result.channels[1] == Channel(result.frames), "the silent channel stays silent");
		}
	}

	TEST_CASE(IrRateConversionTests, aMinimumPhasePeakingEqualizerKeepsItsGainAtPhysicalFrequencies)
	{
		const double amplitude = std::pow(10.0, 6.0 / 40);
		const double w = tau * 3000 / 44100;
		const double alpha = std::sin(w) / (2 * 1.4);
		const double b0 = 1 + alpha * amplitude, b1 = -2 * std::cos(w), b2 = 1 - alpha * amplitude;
		const double a0 = 1 + alpha / amplitude, a1 = b1, a2 = 1 - alpha / amplitude;
		Channel x(4096);
		x[0] = b0 / a0;
		x[1] = (b1 - a1 * x[0]) / a0;
		for (size_t i = 2; i < x.size(); ++i)
			x[i] = ((i == 2 ? b2 : 0) - a1 * x[i - 1] - a2 * x[i - 2]) / a0;
		const auto result = check({x}, Kind::MinimumPhase, 0);
		for (double frequency : {1000, 3000, 10000})
		{
			const auto z = std::polar(1.0, -tau * frequency / 44100);
			const double expected = std::abs((b0 + b1 * z + b2 * z * z) / (a0 + a1 * z + a2 * z * z));
			std::complex<double> response{};
			for (unsigned m = 0; m < result.frames; ++m)
				response += result.channels.front()[m] * std::polar(1.0, -tau * frequency * m / 48000);
			harness.expectNear(20 * std::log10(std::abs(response) / expected), 0, 0.001, "biquad gain error in dB");
		}
	}

	TEST_CASE(IrRateConversionTests, bothEarsShareOneDelayEvenWhenOnlyOneStartsAtZero)
	{
		const auto result = check({impulse(256, 0), impulse(256, 30)}, Kind::Padded, 116);
		checkPeakAndSum(result.channels[0], 116);
		checkPeakAndSum(result.channels[1], 149);
		check({impulse(256, 8)}, Kind::Padded, 107, 48000, 44100);
		check({impulse(256, 8)}, Kind::Padded, 107, 96000, 48000);
		check({impulse(256, 8)}, Kind::Padded, 213, 48000, 96000);
	}

	TEST_CASE(IrRateConversionTests, decayingNoiseAtTheStartNeedsPadding)
	{
		std::mt19937 rng(482);
		std::uniform_real_distribution<double> noise(-1, 1);
		Channel x(8192);
		for (unsigned n = 0; n < x.size(); ++n)
			x[n] = noise(rng) * std::exp(-static_cast<double>(n) / 1323);
		check({x}, Kind::Padded, 116);
	}

	TEST_CASE(IrRateConversionTests, theQuietStartTestIgnoresLowNoiseButNotAnEarlyImpulse)
	{
		std::mt19937 rng(71);
		std::uniform_real_distribution<double> noise(-1, 1);
		Channel x = impulse(4096, 300);
		for (double& v : x)
			v += noise(rng) * std::pow(10.0, -96.0 / 20);
		check({x}, Kind::Centred, 0);
		check({impulse(4096, 8)}, Kind::Padded, 116);
		const auto silent = check({Channel(64)}, Kind::Centred, 0);
		harness.expect(silent.channels.front() == Channel(silent.frames), "a silent file stays silent");
	}
}
