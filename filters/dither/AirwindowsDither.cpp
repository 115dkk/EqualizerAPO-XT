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
#include <bit>
#include <cmath>

// Adapted from Airwindows NotJustAnotherDither and NaturalizeDither by Chris Johnson (MIT); see ThirdPartyNotices.txt.
// https://github.com/airwindows/airwindows/tree/master/plugins/WinVST
namespace
{
constexpr double kDenormalThreshold = 1.18e-23;
constexpr double kDenormalNoise = 1.18e-17;
constexpr double kUint32Maximum = 4294967295.0;

constexpr std::array<double, 11> kPowersOfTen = {
	1.0, 10.0, 100.0, 1000.0, 10000.0, 100000.0,
	1000000.0, 10000000.0, 100000000.0, 1000000000.0, 10000000000.0
};

// 1 / 10^k, raised by 2^-40 of itself. A whole number up to 2^32 divided by
// 10^k is either whole or at least 1e-9 below the next whole number, so the
// raise (under 1e-11 here) cannot reach that number, and it is large enough
// that rounding never leaves an exact quotient just under its digit.
constexpr std::array<double, 10> raisedReciprocals() noexcept
{
	std::array<double, 10> reciprocals = {};
	for (std::size_t power = 0; power < reciprocals.size(); ++power)
		reciprocals[power] = (1.0 + 0x1p-40) / kPowersOfTen[power];
	return reciprocals;
}

// The largest k with 10^k <= 2^exponent, for exponents 0..32.
constexpr std::array<std::uint8_t, 33> powersBelow() noexcept
{
	std::array<std::uint8_t, 33> powers = {};
	double value = 1.0;
	std::uint8_t power = 0;
	for (std::uint8_t& entry : powers)
	{
		if (value >= kPowersOfTen[power + 1U])
			++power;
		entry = power;
		value *= 2.0;
	}
	return powers;
}

constexpr std::array<double, 10> kRaisedReciprocals = raisedReciprocals();
constexpr std::array<std::uint8_t, 33> kPowerBelow = powersBelow();

void resetBins(std::array<double, 10>& bins) noexcept
{
	bins.fill(0.0);
	bins[1] = 301.0;
	bins[2] = 176.0;
	bins[3] = 125.0;
	bins[4] = 97.0;
	bins[5] = 79.0;
	bins[6] = 67.0;
	bins[7] = 58.0;
	bins[8] = 51.0;
	bins[9] = 46.0;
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

// The PCM steps of one depth. The scale is a power of two, so multiplying by
// its reciprocal gives the same value as dividing by it.
struct PcmGrid
{
	explicit PcmGrid(double pcmScale) noexcept
		: scale(pcmScale), stepSize(1.0 / pcmScale), maximum(1.0 - stepSize)
	{
	}

	double toSample(double steps) const noexcept
	{
		return (std::clamp)(steps * stepSize, -1.0, maximum);
	}

	double scale;
	double stepSize;
	double maximum;
};

// An infinite sample (an unstable filter upstream, or a gain such as
// "Copy: L=1.0e308") would keep upstream's digit loops dividing infinity by ten
// forever, in the audio callback, and would take leadingDigit out of its
// tables; a NaN would stay in NJAD's error feedback. Upstream assumes a sane
// signal; this port bounds it first (Codex review of PR #606). In-range samples
// are untouched.
double boundInput(double sample) noexcept
{
	if (!std::isfinite(sample))
		return 0.0;
	return (std::clamp)(sample, -1.0, 1.0);
}

// std::floor and std::ceil are library calls in the builds whose baseline is
// SSE2. Every value here is a bounded sample times a PCM scale of at most
// 2^31, so it fits a 64-bit integer.
double wholeBelow(double value) noexcept
{
	const double whole = static_cast<double>(static_cast<std::int64_t>(value));
	return whole > value ? whole - 1.0 : whole;
}

double wholeAbove(double value) noexcept
{
	return -wholeBelow(-value);
}

// The first decimal digit of a whole number from 1 to 2^32. The original finds
// it by dividing by ten until the value drops below one, up to ten divisions
// per candidate; the digit is the same for every whole number in that range.
std::size_t leadingDigit(double whole) noexcept
{
	const std::size_t exponent = static_cast<std::size_t>(
		std::bit_cast<std::uint64_t>(whole) >> 52) - 1023U;
	std::size_t power = kPowerBelow[exponent];
	power += static_cast<std::size_t>(whole >= kPowersOfTen[power + 1U]);
	return static_cast<std::size_t>(static_cast<int>(whole * kRaisedReciprocals[power]));
}

double benfordTotal(const std::array<double, 10>& bins) noexcept
{
	return (301.0 - bins[1]) + (176.0 - bins[2]) + (125.0 - bins[3])
		+ (97.0 - bins[4]) + (79.0 - bins[5]) + (67.0 - bins[6])
		+ (58.0 - bins[7]) + (51.0 - bins[8]) + (46.0 - bins[9]);
}

// The candidate's score: the total with its own bin raised by one. The bin is
// put back by subtraction, as in the original, so its rounding is the same.
double benfordScore(std::array<double, 10>& bins, std::size_t digit) noexcept
{
	bins[digit] += 1.0;
	const double total = benfordTotal(bins);
	bins[digit] -= 1.0;
	return total;
}

// Chooses between rounding down (true) and up, and counts the chosen digit.
// `peak` receives the highest count a candidate's bin reached, for NJAD's cut.
//
// The original also counts samples whose candidates have no leading digit, in
// bins[10]. Nothing reads that bin, so it is not kept here.
bool chooseLower(std::array<double, 10>& bins, double lower, double upper,
	double& peak) noexcept
{
	peak = 0.0;
	if (upper < 1.0)
		return false; // Neither candidate has a digit: both score zero, a tie.

	const std::size_t upperDigit = leadingDigit(upper);
	if (lower >= 1.0)
	{
		const std::size_t lowerDigit = leadingDigit(lower);
		if (lowerDigit == upperDigit)
		{
			// The same bin gives the same score, and a tie rounds up.
			bins[upperDigit] += 1.0;
			peak = bins[upperDigit];
			return false;
		}
		const double lowerScore = benfordScore(bins, lowerDigit);
		const double upperScore = benfordScore(bins, upperDigit);
		peak = (std::max)(bins[lowerDigit], bins[upperDigit]) + 1.0;
		const bool lowerWins = lowerScore < upperScore;
		bins[lowerWins ? lowerDigit : upperDigit] += 1.0;
		return lowerWins;
	}

	const double upperScore = benfordScore(bins, upperDigit);
	peak = bins[upperDigit] + 1.0;
	if (0.0 < upperScore)
		return true;
	bins[upperDigit] += 1.0;
	return false;
}

double step(dither::airwindows::NjadState& state, double sample, const PcmGrid& grid) noexcept
{
	sample = boundInput(sample);
	if (std::fabs(sample) < kDenormalThreshold)
		sample = static_cast<double>(state.fpd) * kDenormalNoise;
	advanceRandom(state.fpd);

	sample *= grid.scale;
	// 0-1 is now one bit, now we dither.
	const double drySample = sample;
	sample -= state.noiseShaping;

	// The upstream totals tie whenever both candidates are valid. Keep its
	// tie-to-upper behavior because it is part of the plug-in's known sound.
	const double lower = wholeBelow(sample);
	double peak = 0.0;
	const bool lowerWins = chooseLower(state.bins, lower, wholeAbove(sample), peak);
	const double outputSample = lowerWins ? lower : wholeBelow(sample + 1.0);

	if (peak > 982.0)
	{
		for (std::size_t bin = 1; bin <= 9; ++bin)
			state.bins[bin] *= 0.99;
	}
	state.noiseShaping += outputSample - drySample;
	const double limit = std::fabs(sample);
	state.noiseShaping = (std::max)((std::min)(state.noiseShaping, limit), -limit);

	return grid.toSample(outputSample);
}

double step(dither::airwindows::NaturalizeState& state, double sample, const PcmGrid& grid) noexcept
{
	sample = boundInput(sample);
	if (std::fabs(sample) < kDenormalThreshold)
		sample = static_cast<double>(state.fpd) * kDenormalNoise;

	// Airwindows fixes this at 24 bits. EqualizerAPO-XT substitutes the
	// requested PCM scale so the same algorithm can run at 8..32 bits.
	sample *= grid.scale;
	if (sample > 0.0)
		sample += 0.3333333333;
	if (sample < 0.0)
		sample -= 0.3333333333;
	sample += (static_cast<double>(state.fpd) / kUint32Maximum) * 0.6666666666;

	// The upstream totals tie whenever both candidates are valid. Keep its
	// tie-to-upper behavior because it is part of the plug-in's known sound.
	// Upstream ends with a "scaling back" of the bins that always divides by
	// one; it changes nothing and is left out.
	const double lower = wholeBelow(sample);
	const double upper = wholeAbove(sample);
	double peak = 0.0;
	const bool lowerWins = chooseLower(state.bins, lower, upper, peak);

	advanceRandom(state.fpd);
	return grid.toSample(lowerWins ? lower : upper);
}

// The state is worked on in a local copy, so the compiler can keep it in
// registers instead of writing it back for every sample.
template<typename State>
void stepBlock(State& state, double* output, const double* input,
	std::size_t frameCount, double scale) noexcept
{
	const PcmGrid grid(scale);
	State local = state;
	for (std::size_t frame = 0; frame < frameCount; ++frame)
		output[frame] = step(local, input[frame], grid);
	state = local;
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
	return step(state, sample, PcmGrid(scale));
}

double process(NaturalizeState& state, double sample, double scale) noexcept
{
	return step(state, sample, PcmGrid(scale));
}

void process(NjadState& state, double* output, const double* input,
	std::size_t frameCount, double scale) noexcept
{
	stepBlock(state, output, input, frameCount, scale);
}

void process(NaturalizeState& state, double* output, const double* input,
	std::size_t frameCount, double scale) noexcept
{
	stepBlock(state, output, input, frameCount, scale);
}
}
