/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Derived from DDALKKAK EQ (engine/core/Vital) by tetomikubobim.
	SPDX-FileCopyrightText: 2026 tetomikubobim
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "../TestHarness.h"

namespace
{
test::HarnessAccess harness;
using Samples = std::vector<double>;
using Channels = std::vector<Samples>;
using Names = std::vector<std::wstring>;
constexpr double radians = 2.0 * std::numbers::pi / 48000.0;

FilterPtr prepare(std::wstring key, std::wstring text, float rate, const Names& names, unsigned block)
{
	FilterEngine engine;
	ConfigLine line{engine, L"", key, text};
	auto result = config::readEffect(line);
	harness.require(result.filters.size() == 1, "one active effect");
	auto filter = std::move(result.filters.front());
	harness.expect(filter->getInPlace() && !filter->getAllChannels(), "in-place on the current selection");
	harness.expect(filter->initialize(rate, block, names) == names, "preserves channel order");
	return filter;
}

void render(IFilter& filter, Channels& data, unsigned block)
{
	std::vector<double*> pointers(data.size());
	for (size_t offset = 0; offset < data.front().size(); offset += block)
	{
		for (size_t ch = 0; ch < data.size(); ++ch)
			pointers[ch] = data[ch].data() + offset;
		filter.process(pointers.data(), pointers.data(),
			static_cast<unsigned>(std::min<size_t>(block, data.front().size() - offset)));
	}
}

Samples mono(const std::wstring& key, const std::wstring& text, Samples input)
{
	auto filter = prepare(key, text, 48000, {L"L"}, 480);
	Channels data(1);
	data.front() = std::move(input);
	render(*filter, data, 480);
	return std::move(data.front());
}

Samples impulse()
{
	Samples data(16384);
	data.front() = 1.0;
	return data;
}

std::complex<double> spectrum(const Samples& data, double hz)
{
	std::complex<double> sum{};
	for (size_t i = 0; i < data.size(); ++i)
		sum += data[i] * std::polar(1.0, -radians * hz * static_cast<double>(i));
	return sum;
}

TEST_CASE(EffectFilterTests, toneResponsesMatchTheStandaloneCurvesAt48kHz)
{
	struct Point { const wchar_t* key; const wchar_t* settings; double hz; double db; };
	const Point points[] = {
		{L"Contour", L"Amount=100", 20, 0.6}, {L"Contour", L"Amount=100", 100, -2.5},
		{L"Contour", L"Amount=100", 1000, -4.3}, {L"Contour", L"Amount=100", 2000, -5.3},
		{L"Contour", L"Amount=100", 4000, -3.7}, {L"Contour", L"Amount=100", 8000, 0.5},
		{L"Contour", L"Amount=100", 20000, 3.7}, {L"Contour", L"Amount=50", 2400, -2.3},
		{L"Contour", L"Amount=50", 20000, 2.05},
		// Evaluate the same 0.8 power law below and above 8 kHz.
		{L"Contour", L"Amount=100 Frequency=1000", 1000, -3.44},
		{L"Contour", L"Amount=100 Frequency=1000", 8000, 3.25},
		{L"Contour", L"Amount=100 Frequency=16000", 4000, -6.95},
		{L"Contour", L"Amount=100 Frequency=16000", 8000, -7.06},
		{L"BassShape", L"Mode=Deep Amount=100", 20, 18.46}, {L"BassShape", L"Mode=Deep Amount=100", 150, 12.25},
		{L"BassShape", L"Amount=100", 46, 22.8}, {L"BassShape", L"Amount=50", 46, 11.8},
		{L"BassShape", L"Amount=25", 46, 6.05},
		{L"BassShape", L"Mode=Punch Amount=100", 53, 14.6}, {L"BassShape", L"Mode=Punch Amount=50", 58, 7.5},
		{L"BassShape", L"Mode=Punch Amount=20", 89, 4.3}, {L"BassShape", L"Mode=Punch Amount=10", 97, 2.3},
		{L"BassShape", L"Mode=Punch Amount=50", 200, 4.6}, {L"BassShape", L"Mode=Punch Amount=50", 500, 2.8},
		{L"TrebleLift", L"Amount=15", 20000, 1.8}, {L"TrebleLift", L"Amount=50", 20000, 4.9},
		{L"TrebleLift", L"Amount=100", 20000, 8.0}, {L"TrebleLift", L"Amount=50", 5000, -1.9},
		{L"TrebleLift", L"Amount=100 Frequency=2000", 1000, -3.17},
		{L"TrebleLift", L"Amount=100 Frequency=2000", 4000, 8.16}
	};
	for (const auto& point : points)
	{
		const auto response = spectrum(mono(point.key, point.settings, impulse()), point.hz);
		harness.expectNear(20.0 * std::log10(std::abs(response)), point.db, 0.1,
			"standalone gain at " + std::to_string(point.hz) + " Hz");
	}
}

TEST_CASE(EffectFilterTests, onlyPunchTurnsPhaseAtArbitrarilySmallNonzeroAmounts)
{
	const auto dry = impulse();
	for (const auto* key : {L"Contour", L"BassShape", L"TrebleLift"})
	{
		const auto output = mono(key, L"Amount=1e-7", dry);
		harness.expect(std::equal(output.begin(), output.end(), dry.begin(),
			[](double x, double y) { return test::nearlyEqual(x, y, 1e-8); }), "continuous at zero");
	}
	const auto punch = mono(L"BassShape", L"Mode=Punch Amount=1e-7", dry);
	harness.expectNear(std::abs(spectrum(punch, 51.6) + 1.0), 0.0, 1e-7, "half-turn at the band centre");
	harness.expect(mono(L"Contour", L"Frequency=1e-50", dry) == dry, "a degenerate pole bypasses all branches");
}

TEST_CASE(EffectFilterTests, bassBoostIsLimitedInDecibelsRatherThanPercent)
{
	FilterEngine engine;
	std::wstring key = L"BassShape";
	for (std::wstring parameters : {L"Amount=1000%", L"Amount=1000% Compression=50%", L"Mode=Punch Amount=1400%", L"Amount=1e6"})
	{
		ConfigLine line{engine, L"", key, parameters};
		auto result = config::readEffect(line);
		harness.expect(result.kind == LineOutcome::Kind::Malformed && result.reason.find(L"200") != std::wstring::npos,
			"a boost above +200 dB is a line error");
	}
	std::wstring parameters = L"Mode=Punch Amount=1000% Compression=150%";
	ConfigLine line{engine, L"", key, parameters};
	harness.expect(config::readEffect(line).kind == LineOutcome::Kind::Produced,
		"the same amount in Punch is only +146 dB and compression still clamps");
}

TEST_CASE(EffectFilterTests, bassCompressorTurnsDownOnlyTheAddedLowEndWhileItIsLoud)
{
	// The last second of three, when the detector has settled.
	const auto levelOf = [](const std::wstring& settings, double hz, double amplitude) {
		Samples data(3 * 48000);
		for (size_t i = 0; i < data.size(); ++i)
			data[i] = amplitude * std::sin(radians * hz * static_cast<double>(i));
		if (!settings.empty())
			data = mono(L"BassShape", settings, std::move(data));
		const Samples last(data.end() - 48000, data.end());
		return 20.0 * std::log10(std::abs(spectrum(last, hz)) / 24000.0);
	};
	for (const std::wstring mode : {L"Mode=Deep Amount=60", L"Mode=Punch Amount=60"})
	{
		const auto held = mode + L" Compression=80";
		harness.expect(levelOf(mode, 50, 0.2) - levelOf(held, 50, 0.2) > 3.0, "a loud low note is held");
		harness.expectNear(levelOf(held, 50, 0.0005), levelOf(mode, 50, 0.0005), 0.1, "a quiet one is boosted as before");
		harness.expectNear(levelOf(held, 8000, 0.2), levelOf(mode, 8000, 0.2), 0.05, "the highs do not move");
		double before = levelOf(mode, 50, 0.2);
		for (const wchar_t* amount : {L" Compression=25", L" Compression=50", L" Compression=75", L" Compression=100"})
		{
			const double now = levelOf(mode + amount, 50, 0.2);
			harness.expect(now < before, "more compression, less added bass");
			before = now;
		}
		harness.expectNear(levelOf(mode + L" Compression=250", 50, 0.2), before, 1e-9, "100% is the most");
	}
	harness.expect(levelOf(L"Mode=Deep Amount=60 Compression=100", 50, 0.5) > levelOf(L"", 50, 0.5),
		"the bass that was there is not turned down");
}

TEST_CASE(EffectFilterTests, bassCompressorMovesAllChannelsTogether)
{
	auto filter = prepare(L"BassShape", L"Amount=60 Compression=80", 48000, {L"L", L"R"}, 480);
	Channels data(2, Samples(48000));
	for (size_t i = 0; i < data[0].size(); ++i)
	{
		data[0][i] = 0.5 * std::sin(radians * 50.0 * static_cast<double>(i));
		data[1][i] = data[0][i] / 64.0;
	}
	render(*filter, data, 480);
	bool same = true;
	for (size_t i = 0; i < data[0].size(); ++i)
		same = same && test::nearlyEqual(data[1][i] * 64.0, data[0][i], 1e-9);
	harness.expect(same, "the quiet side gets the gain of the loud one, so the image stays");
}

Samples steadySine(double frequency, double amplitude, const std::wstring& settings = L"Amount=100 From=0")
{
	// All test frequencies are multiples of 1 kHz. Take one coherent 48-sample
	// period after the 20 Hz DC block has settled, so every alias is on a bin.
	Samples data(24048);
	for (size_t i = 0; i < data.size(); ++i)
		data[i] = amplitude * std::sin(radians * frequency * static_cast<double>(i % 48));
	const auto output = mono(L"Harmonics", settings, std::move(data));
	return Samples(output.end() - 48, output.end());
}

double level(const Samples& period, double hz)
{
	return 20.0 * std::log10(std::abs(spectrum(period, hz)) / 24.0);
}

TEST_CASE(EffectFilterTests, harmonicsLeavesTheFundamentalAndAddsTheExpectedSecondHarmonic)
{
	for (double db : {-20.0, -6.0, 0.0})
		harness.expectNear(level(steadySine(1000, std::pow(10.0, db / 20.0)), 1000), db, 0.001, "dry fundamental");
	// Taylor expansion: E(u) = -k*tanh(b)*u^2 + O(u^4). At A=0.01 the
	// remainder and the 20 Hz block at 2 kHz together cost less than 0.02 dB.
	const double h2 = 4.0 * std::tanh(0.35) * 0.01 * 0.01 / 2.0;
	harness.expectNear(level(steadySine(1000, 0.01), 2000), 20.0 * std::log10(h2), 0.3, "small-signal H2");
	harness.expectNear(level(steadySine(1000, 0.01, L"Amount=50 From=0"), 2000),
		20.0 * std::log10(h2 / 2.0), 0.3, "amount scales the added signal");
	harness.expect(level(steadySine(1000, 0.01, L"Amount=100 From=8000"), 2000) < -140.0,
		"From rejects low input before shaping");
}

TEST_CASE(EffectFilterTests, secondHarmonicTracksSaturationAndBothHighPassCorners)
{
	// Fourier coefficients of the normalized even tanh at half amount, relative to the input.
	struct Point { double inputDb; double h2Dbc; };
	const Point points[] = {{-40.0, -49.5}, {-20.0, -30.2}, {-6.0, -28.2}, {0.0, -36.9}};
	for (const auto& point : points)
	{
		const auto period = steadySine(1000, std::pow(10.0, point.inputDb / 20.0), L"Amount=50 From=0");
		harness.expectNear(level(period, 2000) - point.inputDb, point.h2Dbc, 0.1,
			"H2 relative to input at " + std::to_string(point.inputDb) + " dBFS");
	}

	// At From, the input gain equals Q. For a 1 kHz input the DC block
	// at 1.5 kHz attenuates H2 by 1.94 dB, versus almost zero at 20 Hz.
	const std::wstring settings = L"Amount=100 From=3000";
	harness.expectNear(level(steadySine(3000, 0.1, settings), 6000), -65.21, 0.1, "H2 at the From corner");
	harness.expectNear(level(steadySine(1000, 0.1, settings), 2000), -90.30, 0.1, "H2 through the From/2 block");
}

TEST_CASE(EffectFilterTests, driveIsTheLevelIntoTheGeneratorAndLeavesTheSignalAlone)
{
	// Small signals make a square law: 6 dB more drive is 12 dB more H2.
	const double driven = level(steadySine(1000, 0.001, L"Amount=100 From=0 Drive=6dB"), 2000);
	const double plain = level(steadySine(1000, 0.001), 2000);
	harness.expectNear(driven - plain, 12.0, 0.05, "quiet passages gain two dB of H2 per dB of drive");
	// Fourier coefficients of the even tanh for a sine 6 dB louder: -31.7 dBFS
	// at -12 dBFS becomes the -28.2 dBFS of a -6 dBFS sine.
	const auto period = steadySine(1000, std::pow(10.0, -12.0 / 20.0), L"Amount=100 From=0 Drive=6dB");
	harness.expectNear(level(period, 2000), -28.2, 0.1, "drive saturates like a louder input");
	harness.expectNear(level(period, 1000), -12.0, 0.001, "drive does not reach the fundamental");
	harness.expect(mono(L"Harmonics", L"Amount=100 From=0 Drive=10000dB", impulse()) == impulse(),
		"a drive that overflows bypasses the effect");
}

TEST_CASE(EffectFilterTests, aliasesStayUnderMinus45dBFSAtTheTopOfTheDriveKnob)
{
	// The worst case is a 19 kHz sine at -6 dBFS, which measures -47.5 dBFS.
	// Doubling the oversampling would lower it at twice the processing time.
	for (int khz : {5, 9, 11, 13, 15, 17, 19})
	{
		const auto period = steadySine(1000.0 * khz, std::pow(10.0, -6.0 / 20.0), L"Amount=100 From=0 Drive=6dB");
		double worst = -300.0;
		for (int bin = 1; bin < 20; ++bin)
			if (bin != khz && bin % (2 * khz) != 0)
				worst = std::max(worst, level(period, 1000.0 * bin));
		harness.expect(worst < -45.0, "alias " + std::to_string(worst) + " dBFS for " + std::to_string(khz) + " kHz input");
	}
}

TEST_CASE(EffectFilterTests, aliasesBelow20kHzStayUnderMinus60dBFS)
{
	for (int khz : {5, 9, 11, 13, 15, 17, 19})
	{
		const auto period = steadySine(1000.0 * khz, std::pow(10.0, -6.0 / 20.0));
		for (int bin = 1; bin < 20; ++bin)
			if (bin != khz && bin % (2 * khz) != 0)
				harness.expect(level(period, 1000.0 * bin) < -60.0, "alias at " + std::to_string(bin)
					+ " kHz for " + std::to_string(khz) + " kHz input");
	}
}

TEST_CASE(EffectFilterTests, harmonicsHasNoDryDelayAndAddsNoSteadyDC)
{
	const std::wstring text = L"Amount=100 From=0";
	const Samples silence(512);
	harness.expect(mono(L"Harmonics", text, silence) == silence, "exact zero for silence");
	auto pos = silence, neg = silence;
	pos[37] = 1.0;
	neg[37] = -1.0;
	const auto a = mono(L"Harmonics", text, pos), b = mono(L"Harmonics", text, neg);
	for (size_t i = 0; i < a.size(); ++i)
		harness.expectNear((a[i] - b[i]) / 2.0, pos[i], 1e-14, "opposite pulses cancel only the even contribution");
	const auto dc = mono(L"Harmonics", text, Samples(24000, 0.1));
	harness.require(dc[480] < 0.1, "the even contribution is negative before DC settles");
	// Once the resamplers settle, a 20 Hz pole retains exp(-2*pi*20*0.01) over 10 ms.
	harness.expectNear((dc[960] - 0.1) / (dc[480] - 0.1), 0.28461, 0.0001, "20 Hz DC block at From=0");
	harness.expectNear(dc.back(), 0.1, 1e-12, "DC blocker removes the added offset");
}

TEST_CASE(EffectFilterTests, widthPairsExactNamesAndLeavesOtherChannelsAlone)
{
	const Names names{L"R", L"C", L"LFE", L"L", L"SL", L"RL", L"SR", L"RR", L"TFL", L"TRL", L"TFR", L"TRR"};
	Channels data;
	for (size_t i = 0; i < names.size(); ++i)
		data.push_back({static_cast<double>(i)});
	auto filter = prepare(L"StereoWidth", L"Width=0", 48000, names, 1);
	harness.expect(!filter->producesTailFromSilentInput(), "full-band width has no tail");
	render(*filter, data, 1);
	harness.expect(data == Channels{{1.5}, {1}, {2}, {1.5}, {5}, {6}, {5}, {6}, {9}, {10}, {9}, {10}},
		"7.1.4 pairs become mono regardless of order");
	for (const Names& selection : {Names{L"L"}, Names{L"l", L"R", L"C"}})
	{
		Channels unpaired(selection.size(), Samples{0.5});
		unpaired[0][0] = 0.25;
		const auto original = unpaired;
		auto single = prepare(L"StereoWidth", L"Width=0", 48000, selection, 1);
		render(*single, unpaired, 1);
		harness.expect(unpaired == original, "an incomplete pair passes unchanged");
	}
}

TEST_CASE(EffectFilterTests, widthKeepsTheSumAndProtectsBassOnAVirtualPair)
{
	for (const auto* setting : {L"Width=200", L"Width=200 Above=150"})
	{
		auto filter = prepare(L"StereoWidth", setting, 48000, {L"one", L"two"}, 480);
		Channels data{impulse(), Samples(16384)};
		render(*filter, data, 480);
		const bool split = filter->producesTailFromSilentInput();
		harness.expect(split == (std::wstring(setting).find(L"Above") != std::wstring::npos), "only Above has state");
		bool sumUnchanged = true;
		for (size_t i = 0; i < data[0].size(); ++i)
		{
			sumUnchanged &= test::nearlyEqual(data[0][i] + data[1][i], i == 0 ? 1.0 : 0.0, 1e-14);
			data[0][i] -= data[1][i];
		}
		harness.expect(sumUnchanged, "sum unchanged throughout the impulse response");
		harness.expectNear(std::abs(spectrum(data[0], 10)), split ? 1.0 : 2.0, 0.01, "low side level");
		harness.expectNear(std::abs(spectrum(data[0], 5000)), 2.0, 0.01, "high side level");
		if (split)
		{
			const auto sideDb = [&](double hz) { return 20.0 * std::log10(std::abs(spectrum(data[0], hz))); };
			harness.expectNear(sideDb(30), 0.47, 0.05, "side below Above");
			harness.expectNear(sideDb(150), 3.98, 0.05, "side at Above");
			harness.expectNear(sideDb(1000), 5.95, 0.05, "side at 1 kHz");
		}
	}
}

TEST_CASE(EffectFilterTests, extremeSettingsRemainStableAcrossRatesAndBlockSizes)
{
	struct Setting { const wchar_t* key; const wchar_t* text; };
	const Setting cases[] = {
		{L"Contour", L"Amount=180 Frequency=22000"}, {L"BassShape", L"Amount=150"},
		{L"BassShape", L"Mode=Punch Amount=150"}, {L"BassShape", L"Amount=150 Compression=100"},
		{L"BassShape", L"Mode=Punch Amount=150 Compression=60"}, {L"TrebleLift", L"Amount=180 Frequency=1e8"},
		{L"Harmonics", L"Amount=180 From=1e8 Drive=60dB"}, {L"StereoWidth", L"Width=300 Above=1e8"}
	};
	for (float rate : {8000.f, 11025.f, 22050.f, 44100.f, 48000.f, 96000.f, 192000.f, 384000.f})
		for (const auto& setting : cases)
		{
			Channels reference;
			for (unsigned block : {1u, 7u, 64u, 480u, 4096u})
			{
				auto filter = prepare(setting.key, setting.text, rate, {L"L", L"R"}, block);
				harness.expect(filter->producesTailFromSilentInput(), "state survives silence");
				Channels data(2, Samples(8193));
				for (size_t i = 0; i < 4000; ++i)
					data[0][i] = std::sin(0.37 * static_cast<double>(i));
				const auto dry = data.front();
				render(*filter, data, block);
				harness.expect(data.front() != dry, "high frequencies are clamped, not bypassed");
				if (block == 1)
					reference = data;
				for (size_t ch = 0; ch < data.size(); ++ch)
					harness.expect(std::equal(data[ch].begin(), data[ch].end(), reference[ch].begin(),
						[](double x, double y) { return std::abs(x) < 100.0 && test::nearlyEqual(x, y, 1e-11); }),
						"finite and independent of block boundaries");
				if (std::wstring(setting.key) != L"StereoWidth")
					harness.expect(data.back() == Samples(8193), "no channel state leaks");
			}
		}
}
}
