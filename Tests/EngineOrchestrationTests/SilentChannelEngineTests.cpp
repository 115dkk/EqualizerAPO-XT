/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Every filter that skips silent channels gives the samples it gives with the
	skipping turned off (issue #696), and a wide device with few channels in use
	costs less.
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
#include "../WavFixtures.h"
#include "EngineOrchestrationTestSupport.h"

namespace
{
constexpr unsigned kFrames = 480;

std::string writeImpulse(test::Harness& harness, unsigned channels, unsigned frames)
{
	std::uint32_t random = 0x2545f491U;
	std::vector<double> samples(static_cast<size_t>(channels) * frames);
	for (size_t i = 0; i < samples.size(); ++i)
	{
		random ^= random << 13;
		random ^= random >> 17;
		random ^= random << 5;
		samples[i] = (static_cast<double>(random) / 4294967296.0 - 0.5) * 0.02;
	}
	const std::wstring path = testDirectory() + L"\\silent-channels-" + std::to_wstring(channels) + L".wav";
	trackWrittenFile(path);
	harness.require(test::writeWavFile(path, 48000, channels, samples), "the impulse response is written");
	return toNarrow(path);
}

// Six channels: always playing, short gaps, long gaps, never, playing only at
// the start, starting late.
bool sounding(unsigned channel, unsigned block)
{
	switch (channel)
	{
	case 0: return true;
	case 1: return block % 7 < 4;
	case 2: return block % 131 < 5;
	case 3: return false;
	case 4: return block < 20;
	default: return block >= 350;
	}
}

std::vector<double> renderEngine(const std::wstring& config, bool skipping, unsigned blocks)
{
	silence::setSkippingEnabledForTests(skipping);
	constexpr unsigned channels = 6;
	FilterEngine engine;
	initializeEngine(engine, 48000, channels, kFrames, config);
	std::uint32_t random = 0x1f2e3d4cU;
	std::vector<double> rendered;
	rendered.reserve(static_cast<size_t>(blocks) * channels * kFrames);
	std::vector<double> input(static_cast<size_t>(channels) * kFrames);
	std::vector<double> output(input.size());
	for (unsigned block = 0; block < blocks; ++block)
	{
		for (unsigned frame = 0; frame < kFrames; ++frame)
		{
			for (unsigned channel = 0; channel < channels; ++channel)
			{
				random ^= random << 13;
				random ^= random >> 17;
				random ^= random << 5;
				double sample = sounding(channel, block)
					? (static_cast<double>(random) / 4294967296.0 - 0.5) * 0.5 : 0.0;
				// The channel that never plays carries a stray subnormal, which
				// the engine's arithmetic treats as zero.
				if (channel == 3 && frame == 7)
					sample = std::numeric_limits<double>::denorm_min();
				input[static_cast<size_t>(frame) * channels + channel] = sample;
			}
		}
		engine.process(output.data(), input.data(), kFrames);
		rendered.insert(rendered.end(), output.begin(), output.end());
	}
	silence::setSkippingEnabledForTests(true);
	return rendered;
}
}

TEST_CASE(EngineOrchestrationTests, testSilentChannelsChangeNoSample)
{
	const std::string impulse = writeImpulse(harness, 2, 24000);
	struct Case {std::string name; std::string text;};
	const Case cases[] = {
		{"Convolution", "Convolution: \"" + impulse + "\"\n"},
		{"MultiConvolution", "MultiConvolution: 1=0+1 2=1 3=0.5*0 4=1 5=0 6=0+1 \"" + impulse + "\"\n"},
		{"GraphicEQ", "GraphicEQ: 20 0; 1000 -4; 20000 2\n"},
		{"Hilbert", "Hilbert: Shift=ALL Direction=+90\n"},
		{"parametric filters", "Filter: ON PK Fc 1000 Hz Gain -3 dB Q 2\nFilter: ON LS Fc 80 Hz Gain 4 dB\n"
			"Filter: ON HP Fc 30 Hz\nChannel: 2 3 4 5 6\nFilter: ON PK Fc 4000 Hz Gain 2 dB Q 1\n"
			"Channel: 3\nFilter: ON PK Fc 500 Hz Gain 2 dB Q 1\n"},
		{"IIR", "Filter: ON IIR Order 4 Coefficients 0.1 0.2 0.1 0 0 1 -0.5 0.1 0 0\n"},
		{"tone effects", "Contour: Amount=50%\nBassShape: Mode=Punch Amount=40%\nTrebleLift: Amount=40%\n"},
		{"compressed BassShape", "BassShape: Mode=Punch Amount=40% Compression=50%\n"},
		{"Harmonics", "Harmonics: Amount=40% From=3000Hz\n"},
		{"fractional Delay", "Delay: 100.5 samples\n"},
		{"a chain", "Preamp: -3 dB\nFilter: ON PK Fc 1000 Hz Gain -3 dB Q 2\nDelay: 1.01 ms\n"
			"GraphicEQ: 20 0; 1000 -4; 20000 2\nCopy: 4=0.5*3 5=2\nHarmonics: Amount=20% From=2000Hz\n"},
	};
	for (const Case& tested : cases)
	{
		const std::wstring config = writeConfig(harness, L"silent-channels.txt", tested.text);
		const std::vector<double> expected = renderEngine(config, false, 420);
		const std::vector<double> actual = renderEngine(config, true, 420);
		size_t mismatches = 0;
		double loudest = 0.0;
		size_t changedByFilter = 0;
		for (size_t i = 0; i < expected.size(); ++i)
		{
			mismatches += !(actual[i] == expected[i]);
			loudest = (std::max)(loudest, std::abs(expected[i]));
			// Channel 5 (index 4) plays only at the start: a line that was not
			// loaded would leave nothing after it stops.
			if (i % 6 == 4 && i / 6 >= 20 * kFrames && expected[i] != 0.0)
				changedByFilter++;
		}
		harness.expectEqual(mismatches, size_t{0}, tested.name + ": skipping changes no sample");
		harness.expectTrue(loudest > 0.01 && changedByFilter != 0,
			tested.name + ": the line was loaded and its tail is part of the comparison");
	}
}

TEST_CASE(EngineOrchestrationTests, testUnusedChannelsCostLess)
{
#ifdef __SANITIZE_ADDRESS__
	std::printf("Unused channel cost: skipped under AddressSanitizer, which changes the measured times\n");
#else
	constexpr unsigned channels = 20;
	std::string filters;
	for (int band = 0; band < 8; ++band)
		filters += "Filter: ON PK Fc " + std::to_string(100 << band) + " Hz Gain -2 dB Q 1\n";
	struct Case {std::string name; std::string text;};
	const Case cases[] = {
		{"GraphicEQ", "GraphicEQ: 20 0; 1000 -4; 20000 2\n"},
		{"parametric filters", filters},
		{"Harmonics", "Harmonics: Amount=40% From=3000Hz\n"},
	};
	for (const Case& tested : cases)
	{
		const std::wstring config = writeConfig(harness, L"unused-channels.txt", tested.text);
		std::vector<double> input(static_cast<size_t>(channels) * kFrames, 0.0);
		std::vector<double> output(input.size());
		for (unsigned frame = 0; frame < kFrames; ++frame)
			input[static_cast<size_t>(frame) * channels] = 0.25 * std::sin(0.1 * frame);
		FilterEngine skippingEngine;
		FilterEngine computingEngine;
		initializeEngine(skippingEngine, 48000, channels, kFrames, config);
		initializeEngine(computingEngine, 48000, channels, kFrames, config);
		const auto cost = [&](FilterEngine& engine, bool skipping) {
			silence::setSkippingEnabledForTests(skipping);
			const auto start = std::chrono::steady_clock::now();
			for (int block = 0; block < 60; ++block)
				engine.process(output.data(), input.data(), kFrames);
			const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
			silence::setSkippingEnabledForTests(true);
			return taken.count();
		};
		// In turns, so that a shared runner's slow moment meets both.
		double skipped = std::numeric_limits<double>::infinity();
		double computed = skipped;
		for (int run = 0; run < 20; ++run)
		{
			skipped = (std::min)(skipped, cost(skippingEngine, true));
			computed = (std::min)(computed, cost(computingEngine, false));
		}
		std::printf("One of 20 channels in use, %s: %.2f ms, %.2f ms without skipping\n",
			tested.name.c_str(), skipped * 1e3, computed * 1e3);
		harness.expectTrue(skipped * 1.5 < computed,
			tested.name + ": 19 unused channels do not cost what they did");
	}
#endif
}
