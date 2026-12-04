/*
MIT License

Copyright (c) 2018 Chris Johnson

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include "stdafx.h"

#include "filters/dither/AirwindowsDither.h"

#include <algorithm>
#include <cmath>

// Adapted from Airwindows NotJustAnotherDither and NaturalizeDither by Chris Johnson (MIT); see ThirdPartyNotices.txt.
// https://github.com/airwindows/airwindows/tree/master/plugins/WinVST
namespace
{
constexpr double kDenormalThreshold = 1.18e-23;
constexpr double kDenormalNoise = 1.18e-17;
constexpr double kUint32Maximum = 4294967295.0;

void resetBins(std::array<double, 13>& bins) noexcept
{
	bins.fill(0.0);
	bins[0] = 1000.0;
	bins[1] = 301.0;
	bins[2] = 176.0;
	bins[3] = 125.0;
	bins[4] = 97.0;
	bins[5] = 79.0;
	bins[6] = 67.0;
	bins[7] = 58.0;
	bins[8] = 51.0;
	bins[9] = 46.0;
	bins[10] = 1000.0;
}

std::uint32_t guardedSeed(std::uint32_t seed) noexcept
{
	return seed < 16386 ? seed + 16386 : seed;
}

void advanceRandom(std::uint32_t& fpd) noexcept
{
	fpd ^= fpd << 13;
	fpd ^= fpd >> 17;
	fpd ^= fpd << 5;
}

double clampPcm(double sample, double scale) noexcept
{
	return (std::clamp)(sample, -1.0, (scale - 1.0) / scale);
}

// An infinite sample (an unstable filter upstream, or a gain such as
// "Copy: L=1.0e308") would keep the Benford normalization loops dividing
// infinity by ten forever, in the audio callback, and a NaN would stay in
// NJAD's error feedback. Upstream assumes a sane signal; this port bounds it
// first (Codex review of PR #606). In-range samples are untouched.
double boundInput(double sample) noexcept
{
	if (!std::isfinite(sample))
		return 0.0;
	return (std::clamp)(sample, -1.0, 1.0);
}

double benfordTotal(const std::array<double, 13>& bins) noexcept
{
	return (301.0 - bins[1]) + (176.0 - bins[2]) + (125.0 - bins[3])
		+ (97.0 - bins[4]) + (79.0 - bins[5]) + (67.0 - bins[6])
		+ (58.0 - bins[7]) + (51.0 - bins[8]) + (46.0 - bins[9]);
}
}

namespace dither::airwindows
{
void reset(NjadState& state, std::uint32_t seed) noexcept
{
	resetBins(state.bins);
	state.noiseShaping = 0.0;
	state.fpd = guardedSeed(seed);
}

void reset(NaturalizeState& state, std::uint32_t seed) noexcept
{
	resetBins(state.bins);
	state.fpd = guardedSeed(seed);
}

void resetErrorFeedback(NjadState& state) noexcept
{
	state.noiseShaping = 0.0;
}

double process(NjadState& state, double sample, double scale) noexcept
{
	const double outScale = (std::max)(scale, 8.0);
	sample = boundInput(sample);
	if (std::fabs(sample) < kDenormalThreshold)
		sample = static_cast<double>(state.fpd) * kDenormalNoise;
	advanceRandom(state.fpd);

	sample *= scale;
	// 0-1 is now one bit, now we dither.
	bool cutbins = false;
	const double drySample = sample;
	sample -= state.noiseShaping;

	// Begin the left-channel half of NotJustAnotherDither's double path.
	double benfordize = std::floor(sample);
	while (benfordize >= 1.0)
		benfordize /= 10.0;
	while (benfordize < 1.0 && benfordize > 0.0000001)
		benfordize *= 10.0;
	int hotbinA = static_cast<int>(std::floor(benfordize));
	double totalA = 0.0;
	if (hotbinA > 0 && hotbinA < 10)
	{
		state.bins[hotbinA] += 1.0;
		if (state.bins[hotbinA] > 982.0)
			cutbins = true;
		totalA = benfordTotal(state.bins);
		state.bins[hotbinA] -= 1.0;
	}
	else
	{
		hotbinA = 10;
	}

	benfordize = std::ceil(sample);
	while (benfordize >= 1.0)
		benfordize /= 10.0;
	while (benfordize < 1.0 && benfordize > 0.0000001)
		benfordize *= 10.0;
	int hotbinB = static_cast<int>(std::floor(benfordize));
	double totalB = 0.0;
	if (hotbinB > 0 && hotbinB < 10)
	{
		state.bins[hotbinB] += 1.0;
		if (state.bins[hotbinB] > 982.0)
			cutbins = true;
		totalB = benfordTotal(state.bins);
		state.bins[hotbinB] -= 1.0;
	}
	else
	{
		hotbinB = 10;
	}

	double outputSample;
	// The upstream totals tie whenever both candidates are valid. Keep its
	// tie-to-B behavior because it is part of the plug-in's known sound.
	if (totalA < totalB)
	{
		state.bins[hotbinA] += 1.0;
		outputSample = std::floor(sample);
	}
	else
	{
		state.bins[hotbinB] += 1.0;
		outputSample = std::floor(sample + 1.0);
	}

	if (cutbins)
	{
		for (int bin = 1; bin <= 10; ++bin)
			state.bins[bin] *= 0.99;
	}
	state.noiseShaping += outputSample - drySample;
	if (state.noiseShaping > std::fabs(sample))
		state.noiseShaping = std::fabs(sample);
	if (state.noiseShaping < -std::fabs(sample))
		state.noiseShaping = -std::fabs(sample);

	return clampPcm(outputSample / outScale, scale);
}

double process(NaturalizeState& state, double sample, double scale) noexcept
{
	sample = boundInput(sample);
	if (std::fabs(sample) < kDenormalThreshold)
		sample = static_cast<double>(state.fpd) * kDenormalNoise;

	// Airwindows fixes this at 24 bits. EqualizerAPO-XT substitutes the
	// requested PCM scale so the same algorithm can run at 8..32 bits.
	sample *= scale;
	if (sample > 0.0)
		sample += 0.3333333333;
	if (sample < 0.0)
		sample -= 0.3333333333;
	sample += (static_cast<double>(state.fpd) / kUint32Maximum) * 0.6666666666;

	// Begin the left-channel half of NaturalizeDither's double path.
	double benfordize = std::floor(sample);
	while (benfordize >= 1.0)
		benfordize /= 10.0;
	if (benfordize < 1.0)
		benfordize *= 10.0;
	if (benfordize < 1.0)
		benfordize *= 10.0;
	int hotbinA = static_cast<int>(std::floor(benfordize));
	double totalA = 0.0;
	if (hotbinA > 0 && hotbinA < 10)
	{
		state.bins[hotbinA] += 1.0;
		totalA = benfordTotal(state.bins);
		state.bins[hotbinA] -= 1.0;
	}
	else
	{
		hotbinA = 10;
	}

	benfordize = std::ceil(sample);
	while (benfordize >= 1.0)
		benfordize /= 10.0;
	if (benfordize < 1.0)
		benfordize *= 10.0;
	if (benfordize < 1.0)
		benfordize *= 10.0;
	int hotbinB = static_cast<int>(std::floor(benfordize));
	double totalB = 0.0;
	if (hotbinB > 0 && hotbinB < 10)
	{
		state.bins[hotbinB] += 1.0;
		totalB = benfordTotal(state.bins);
		state.bins[hotbinB] -= 1.0;
	}
	else
	{
		hotbinB = 10;
	}

	// The upstream totals tie whenever both candidates are valid. Keep its
	// tie-to-B behavior because it is part of the plug-in's known sound.
	if (totalA < totalB)
	{
		state.bins[hotbinA] += 1.0;
		sample = std::floor(sample);
	}
	else
	{
		state.bins[hotbinB] += 1.0;
		sample = std::ceil(sample);
	}

	totalA = state.bins[1] + state.bins[2] + state.bins[3]
		+ state.bins[4] + state.bins[5] + state.bins[6]
		+ state.bins[7] + state.bins[8] + state.bins[9];
	totalA /= 1000.0;
	// Upstream deliberately keeps this no-op "scaling back" assignment to
	// retain the old NJAD behavior.
	// cppcheck-suppress redundantAssignment
	totalA = 1.0;
	for (int bin = 1; bin <= 9; ++bin)
		state.bins[bin] /= totalA;
	state.bins[10] /= 2.0;

	sample /= scale;
	advanceRandom(state.fpd);
	return clampPcm(sample, scale);
}
}
