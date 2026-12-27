/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Leaving out the work of a silent channel must not change a sample: the
	convolver and the velvet processor are compared with themselves with the
	skipping turned off, across gaps of every length that matters to their
	schedules.
*/

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "dsp/SilentChannels.h"
#include "filters/velvet/VelvetProcessor.h"
#include "libHybridConv-0.1.1/libHybridConv_eapo.h"
#include "../TestHarness.h"

namespace
{
test::HarnessAccess harness;

class SkippingDisabled
{
public:
	SkippingDisabled() {silence::setSkippingEnabledForTests(false);}
	~SkippingDisabled() {silence::setSkippingEnabledForTests(true);}
	SkippingDisabled(const SkippingDisabled&) = delete;
	SkippingDisabled& operator=(const SkippingDisabled&) = delete;
};

double nextRandom(std::uint32_t& state)
{
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return static_cast<double>(state) / 4294967296.0 - 0.5;
}

std::vector<double> impulseOf(int length)
{
	std::uint32_t random = 0x51f15eedU;
	std::vector<double> impulse(static_cast<size_t>(length));
	for (double& value : impulse)
		value = nextRandom(random) / std::sqrt(static_cast<double>(length));
	return impulse;
}

// Runs the blocks marked in `sounding` through a fresh convolver.
std::vector<double> render(const std::vector<double>& impulse, int blockLength,
	const std::vector<bool>& sounding)
{
	HConvPartitioned filter = {};
	hcInitPartitioned(&filter, impulse.data(), static_cast<int>(impulse.size()), blockLength);
	const size_t length = static_cast<size_t>(blockLength);
	std::uint32_t random = 0x1234567U;
	std::vector<double> input(length);
	std::vector<double> output(sounding.size() * length, 9.0);
	for (size_t block = 0; block < sounding.size(); ++block)
	{
		for (double& value : input)
			value = sounding[block] ? nextRandom(random) : 0.0;
		hcPutPartitioned(&filter, input.data());
		hcProcessPartitioned(&filter);
		hcGetPartitioned(&filter, output.data() + block * length);
	}
	hcClosePartitioned(&filter);
	return output;
}
}

TEST_CASE(SilentChannelTests, testDigitalSilenceIsExactZeroOnly)
{
	for (size_t count : {0U, 1U, 3U, 7U, 16U, 33U, 64U, 480U})
	{
		std::vector<double> samples(count, 0.0);
		harness.expectTrue(silence::isDigital(samples.data(), count), "zeros are silence");
		for (size_t i = 0; i < count; ++i)
		{
			for (double value : {1.0, -1.0e-300, std::numeric_limits<double>::infinity(),
				std::numeric_limits<double>::quiet_NaN()})
			{
				samples[i] = value;
				harness.require(!silence::isDigital(samples.data(), count),
					"one sample that is not zero is found at every position");
			}
			samples[i] = i % 2 == 0 ? 0.0 : -0.0;
		}
		harness.expectTrue(silence::isDigital(samples.data(), count), "a negative zero is silence");
	}
}

TEST_CASE(SilentChannelTests, testConvolverGapsChangeNoSample)
{
	struct Shape {int impulseLength; int blockLength;};
	for (const Shape shape : {Shape{40, 64}, Shape{900, 64}, Shape{5000, 64}, Shape{20000, 128},
		Shape{32768, 512}, Shape{48000, 480}})
	{
		const std::vector<double> impulse = impulseOf(shape.impulseLength);
		const size_t factor = [&] {
			HConvPartitioned probe = {};
			hcInitPartitioned(&probe, impulse.data(), shape.impulseLength, shape.blockLength);
			const int result = (std::max)(probe.tailfactor, 1);
			hcClosePartitioned(&probe);
			return static_cast<size_t>(result);
		}();
		const size_t impulseBlocks = static_cast<size_t>(shape.impulseLength / shape.blockLength) + 1;
		const size_t rest = impulseBlocks + 4 * factor;

		// Starts silent, then comes back at every offset of the tail's K-block
		// groups: after short gaps, while the response still rings, and after
		// long ones, when everything has faded.
		std::vector<bool> sounding(3, false);
		const auto silentUntil = [&](size_t blocks, size_t offset) {
			sounding.insert(sounding.end(), blocks, false);
			while (sounding.size() % factor != offset)
				sounding.push_back(false);
		};
		for (size_t offset = 0; offset < factor; ++offset)
		{
			sounding.insert(sounding.end(), 1 + offset % 3, true);
			silentUntil(1, offset);
			sounding.insert(sounding.end(), 2, true);
			silentUntil(factor + 1, offset);
			sounding.insert(sounding.end(), 2, true);
			silentUntil(rest, offset);
		}
		sounding.insert(sounding.end(), 5, true);
		silentUntil(rest, 0);

		std::vector<double> expected;
		{
			const SkippingDisabled off;
			expected = render(impulse, shape.blockLength, sounding);
		}
		const std::vector<double> actual = render(impulse, shape.blockLength, sounding);
		size_t mismatches = 0;
		for (size_t i = 0; i < expected.size(); ++i)
			mismatches += !(actual[i] == expected[i]);
		const std::string name = std::to_string(shape.impulseLength) + " taps in blocks of "
			+ std::to_string(shape.blockLength);
		harness.expectEqual(mismatches, size_t{0}, name + ": gaps change no sample");
		harness.expectTrue(silence::isDigital(actual.data() + actual.size() - shape.blockLength,
			static_cast<size_t>(shape.blockLength)), name + ": the output ends in exact zeros");
	}
}

TEST_CASE(SilentChannelTests, testConvolverSkipsTheWorkOfASilentChannel)
{
#ifdef __SANITIZE_ADDRESS__
	std::printf("Silent convolver cost: skipped under AddressSanitizer, which changes the measured times\n");
#else
	const std::vector<double> impulse = impulseOf(48000);
	const auto cost = [&] {
		const std::vector<bool> silent(3000, false);
		double best = std::numeric_limits<double>::infinity();
		for (int run = 0; run < 3; ++run)
		{
			const auto start = std::chrono::steady_clock::now();
			const std::vector<double> output = render(impulse, 480, silent);
			best = (std::min)(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
			harness.expectTrue(silence::isDigital(output.data(), output.size()), "silence in, silence out");
		}
		return best;
	};
	const double skipped = cost();
	const SkippingDisabled off;
	const double computed = cost();
	std::printf("Silent convolver, 3000 blocks: %.2f ms, %.2f ms without skipping\n", skipped * 1e3, computed * 1e3);
	// Both include building the filter. The margin is wide on purpose: it only
	// has to tell working from not working.
	harness.expectTrue(skipped * 2.0 < computed, "a silent channel takes less than half the time");
#endif
}

TEST_CASE(SilentChannelTests, testVelvetGapsChangeNoSample)
{
	velvet::Parameters parameters;
	parameters.seed = 987654321;
	parameters.refreshSeconds = 0.1;
	parameters.transitionMs = 40.0;
	parameters.amount = 0.8;

	const auto run = [&](bool skipping) {
		velvet::Processor processor;
		harness.require(processor.prepare(48000.0, 4) && processor.setParameters(parameters),
			"Velvet prepares for the gap test");
		processor.setSilenceSkipping(skipping);
		std::uint32_t random = 0x7654321U;
		std::vector<double> rendered;
		const std::size_t sizes[] = {480, 480, 17, 480, 333};
		for (std::size_t block = 0; block < 400; ++block)
		{
			const std::size_t frames = sizes[block % 5];
			// Always, in bursts with short gaps, in bursts with long gaps, never.
			const bool sounding[] = {true, block % 4 < 2, block % 90 < 3, false};
			std::vector<std::vector<double>> buffers(4, std::vector<double>(frames, 0.0));
			std::vector<double*> pointers;
			for (std::size_t channel = 0; channel < 4; ++channel)
			{
				for (double& value : buffers[channel])
					value = sounding[channel] ? nextRandom(random) : 0.0;
				pointers.push_back(buffers[channel].data());
			}
			processor.process(pointers.data(), pointers.data(), frames);
			for (const std::vector<double>& buffer : buffers)
				rendered.insert(rendered.end(), buffer.begin(), buffer.end());
		}
		return rendered;
	};
	const std::vector<double> expected = run(false);
	const std::vector<double> actual = run(true);
	std::size_t mismatches = 0;
	for (std::size_t i = 0; i < expected.size(); ++i)
		mismatches += !(actual[i] == expected[i]);
	harness.expectEqual(mismatches, std::size_t{0},
		"gaps change no sample while the pattern keeps renewing");
}
