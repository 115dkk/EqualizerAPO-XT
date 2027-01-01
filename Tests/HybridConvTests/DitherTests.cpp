/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Regression coverage for the Dither command grammar, depth selection,
	quantizers, the Airwindows ports, silence handling and PCM clamping.
*/

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "filters/DitherCommand.h"
#include "filters/DitherFilter.h"
#include "filters/dither/DitherKernels.h"
#include "../TestHarness.h"

namespace
{
test::HarnessAccess harness;

constexpr std::uint32_t kReferenceSeed = 0x31415926U;
constexpr double kUint32Maximum = 4294967295.0;

void expectCommand(const std::wstring& parameters, DitherAlgorithm algorithm,
	unsigned depth, const std::wstring& serialized)
{
	DitherCommand command;
	std::wstring error;
	harness.require(DitherCommand::parse(L"Dither", parameters, command, error),
		"Dither command is recognized");
	harness.expect(command.problem == DitherProblem::None, "valid parameters have no problem to translate");
	harness.expectTrue(error.empty(), "valid parameters have no error to log");
	harness.expectEqual(static_cast<int>(command.algorithm), static_cast<int>(algorithm),
		"Dither algorithm is parsed");
	harness.expectEqual(command.depth, depth, "Dither depth is parsed");
	harness.expectTrue(command.serialize() == serialized,
		"Dither command has canonical serialization");
}

void expectMalformed(const std::wstring& parameters, DitherProblem problem)
{
	DitherCommand command;
	std::wstring error;
	harness.require(!DitherCommand::parse(L"Dither", parameters, command, error),
		"a malformed Dither line fails to parse");
	harness.expectTrue(!error.empty(), "malformed Dither parameters have a reason");
	// The Editor translates the reason by this code (DitherCardModel).
	harness.expect(command.problem == problem, "malformed Dither parameters name the right problem");
}

// MIT License
//
// Copyright (c) 2018 Chris Johnson
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// The process bodies below are verbatim one-channel copies of the Airwindows
// processDoubleReplacing loops, with only the settled scale and fixed-seed
// substitutions and surrounding class references needed by this test.
class ReferenceNjad
{
public:
	ReferenceNjad(unsigned depth, std::uint32_t seed)
		: scaleFactor_(std::ldexp(1.0, static_cast<int>(depth) - 1)), fpdL_(seed)
	{
		bynL_[0] = 1000;
		bynL_[1] = 301;
		bynL_[2] = 176;
		bynL_[3] = 125;
		bynL_[4] = 97;
		bynL_[5] = 79;
		bynL_[6] = 67;
		bynL_[7] = 58;
		bynL_[8] = 51;
		bynL_[9] = 46;
		bynL_[10] = 1000;
		noiseShapingL_ = 0.0;
	}

	double process(double input)
	{
		double outScale = scaleFactor_;
		if (outScale < 8.0) outScale = 8.0;

		double inputSampleL = input;
		if (fabs(inputSampleL)<1.18e-23) inputSampleL = fpdL_ * 1.18e-17;
		fpdL_ ^= fpdL_ << 13; fpdL_ ^= fpdL_ >> 17; fpdL_ ^= fpdL_ << 5;

		inputSampleL *= scaleFactor_;
		//0-1 is now one bit, now we dither

		//begin Not Just Another Dither
		bool cutbinsL; cutbinsL = false;
		double drySampleL; drySampleL = inputSampleL;
		inputSampleL -= noiseShapingL_;

		//NJAD L
		double benfordize; benfordize = floor(inputSampleL);
		while (benfordize >= 1.0) benfordize /= 10;
		while (benfordize < 1.0 && benfordize > 0.0000001) benfordize *= 10;
		int hotbinA; hotbinA = static_cast<int>(floor(benfordize));
		//hotbin becomes the Benford bin value for this number floored
		double totalA; totalA = 0;
		if ((hotbinA > 0) && (hotbinA < 10))
		{
			bynL_[hotbinA] += 1; if (bynL_[hotbinA] > 982) cutbinsL = true;
			totalA += (301-bynL_[1]); totalA += (176-bynL_[2]); totalA += (125-bynL_[3]);
			totalA += (97-bynL_[4]); totalA += (79-bynL_[5]); totalA += (67-bynL_[6]);
			totalA += (58-bynL_[7]); totalA += (51-bynL_[8]); totalA += (46-bynL_[9]);
			bynL_[hotbinA] -= 1;
		} else hotbinA = 10;
		//produce total number- smaller is closer to Benford real

		benfordize = ceil(inputSampleL);
		while (benfordize >= 1.0) benfordize /= 10;
		while (benfordize < 1.0 && benfordize > 0.0000001) benfordize *= 10;
		int hotbinB; hotbinB = static_cast<int>(floor(benfordize));
		//hotbin becomes the Benford bin value for this number ceiled
		double totalB; totalB = 0;
		if ((hotbinB > 0) && (hotbinB < 10))
		{
			bynL_[hotbinB] += 1; if (bynL_[hotbinB] > 982) cutbinsL = true;
			totalB += (301-bynL_[1]); totalB += (176-bynL_[2]); totalB += (125-bynL_[3]);
			totalB += (97-bynL_[4]); totalB += (79-bynL_[5]); totalB += (67-bynL_[6]);
			totalB += (58-bynL_[7]); totalB += (51-bynL_[8]); totalB += (46-bynL_[9]);
			bynL_[hotbinB] -= 1;
		} else hotbinB = 10;
		//produce total number- smaller is closer to Benford real

		double outputSampleL;
		if (totalA < totalB) {bynL_[hotbinA] += 1; outputSampleL = floor(inputSampleL);}
		else {bynL_[hotbinB] += 1; outputSampleL = floor(inputSampleL+1);}
		//assign the relevant one to the delay line
		//and floor/ceil signal accordingly
		if (cutbinsL) {
			bynL_[1] *= 0.99; bynL_[2] *= 0.99; bynL_[3] *= 0.99; bynL_[4] *= 0.99; bynL_[5] *= 0.99;
			bynL_[6] *= 0.99; bynL_[7] *= 0.99; bynL_[8] *= 0.99; bynL_[9] *= 0.99; bynL_[10] *= 0.99;
		}
		noiseShapingL_ += outputSampleL - drySampleL;
		if (noiseShapingL_ > fabs(inputSampleL)) noiseShapingL_ = fabs(inputSampleL);
		if (noiseShapingL_ < -fabs(inputSampleL)) noiseShapingL_ = -fabs(inputSampleL);
		//finished NJAD L

		inputSampleL = outputSampleL / outScale;

		if (inputSampleL > 1.0) inputSampleL = 1.0;
		if (inputSampleL < -1.0) inputSampleL = -1.0;
		return inputSampleL;
	}

private:
	double scaleFactor_ = 1.0;
	std::array<double, 13> bynL_ = {};
	double noiseShapingL_ = 0.0;
	std::uint32_t fpdL_ = 0;
};

class ReferenceNaturalize
{
public:
	ReferenceNaturalize(unsigned depth, std::uint32_t seed)
		: scale_(std::ldexp(1.0, static_cast<int>(depth) - 1)), fpdL_(seed)
	{
		bynL_[0] = 1000;
		bynL_[1] = 301;
		bynL_[2] = 176;
		bynL_[3] = 125;
		bynL_[4] = 97;
		bynL_[5] = 79;
		bynL_[6] = 67;
		bynL_[7] = 58;
		bynL_[8] = 51;
		bynL_[9] = 46;
		bynL_[10] = 1000;
	}

	double process(double input)
	{
		double inputSampleL = input;
		double benfordize;
		int hotbinA;
		int hotbinB;
		double totalA;
		double totalB;

		if (fabs(inputSampleL)<1.18e-23) inputSampleL = fpdL_ * 1.18e-17;

		inputSampleL *= scale_;
		//0-1 is now one bit, now we dither

		if (inputSampleL > 0) inputSampleL += (0.3333333333);
		if (inputSampleL < 0) inputSampleL -= (0.3333333333);
		inputSampleL += (double(fpdL_)/kUint32Maximum)*0.6666666666;

		//begin L
		benfordize = floor(inputSampleL);
		while (benfordize >= 1.0) {benfordize /= 10;}
		if (benfordize < 1.0) {benfordize *= 10;}
		if (benfordize < 1.0) {benfordize *= 10;}
		// Only the cast differs from the original: at 32 bits a negative value
		// times 100 leaves int's range. Every value below 1 means "no digit".
		hotbinA = static_cast<int>(floor((std::max)(benfordize, -1.0)));
		//hotbin becomes the Benford bin value for this number floored
		totalA = 0;
		if ((hotbinA > 0) && (hotbinA < 10))
		{
			bynL_[hotbinA] += 1;
			totalA += (301-bynL_[1]);
			totalA += (176-bynL_[2]);
			totalA += (125-bynL_[3]);
			totalA += (97-bynL_[4]);
			totalA += (79-bynL_[5]);
			totalA += (67-bynL_[6]);
			totalA += (58-bynL_[7]);
			totalA += (51-bynL_[8]);
			totalA += (46-bynL_[9]);
			bynL_[hotbinA] -= 1;
		} else {hotbinA = 10;}
		//produce total number- smaller is closer to Benford real

		benfordize = ceil(inputSampleL);
		while (benfordize >= 1.0) {benfordize /= 10;}
		if (benfordize < 1.0) {benfordize *= 10;}
		if (benfordize < 1.0) {benfordize *= 10;}
		hotbinB = static_cast<int>(floor((std::max)(benfordize, -1.0)));
		//hotbin becomes the Benford bin value for this number ceiled
		totalB = 0;
		if ((hotbinB > 0) && (hotbinB < 10))
		{
			bynL_[hotbinB] += 1;
			totalB += (301-bynL_[1]);
			totalB += (176-bynL_[2]);
			totalB += (125-bynL_[3]);
			totalB += (97-bynL_[4]);
			totalB += (79-bynL_[5]);
			totalB += (67-bynL_[6]);
			totalB += (58-bynL_[7]);
			totalB += (51-bynL_[8]);
			totalB += (46-bynL_[9]);
			bynL_[hotbinB] -= 1;
		} else {hotbinB = 10;}
		//produce total number- smaller is closer to Benford real

		if (totalA < totalB)
		{
			bynL_[hotbinA] += 1;
			inputSampleL = floor(inputSampleL);
		}
		else
		{
			bynL_[hotbinB] += 1;
			inputSampleL = ceil(inputSampleL);
		}
		//assign the relevant one to the delay line
		//and floor/ceil signal accordingly

		totalA = bynL_[1] + bynL_[2] + bynL_[3] + bynL_[4] + bynL_[5] + bynL_[6] + bynL_[7] + bynL_[8] + bynL_[9];
		totalA /= 1000;
		// The reference copies the original verbatim, including this no-op;
		// cppcheck-suppress redundantAssignment
		totalA = 1; // spotted by Laserbat: this 'scaling back' code doesn't. It always divides by the fallback of 1. Old NJAD doesn't scale back the things we're comparing against. Kept to retain known behavior, use the one in StudioTan and Monitoring for a tuned-as-intended NJAD.
		bynL_[1] /= totalA;
		bynL_[2] /= totalA;
		bynL_[3] /= totalA;
		bynL_[4] /= totalA;
		bynL_[5] /= totalA;
		bynL_[6] /= totalA;
		bynL_[7] /= totalA;
		bynL_[8] /= totalA;
		bynL_[9] /= totalA;
		bynL_[10] /= 2; //catchall for garbage data
		//end L

		inputSampleL /= scale_;

		fpdL_ ^= fpdL_ << 13; fpdL_ ^= fpdL_ >> 17; fpdL_ ^= fpdL_ << 5;
		//pseudorandom number updater
		return inputSampleL;
	}

private:
	double scale_ = 1.0;
	std::array<double, 13> bynL_ = {};
	std::uint32_t fpdL_ = 0;
};

double goertzelMagnitude(const std::vector<double>& samples,
	double frequency, double sampleRate)
{
	const double omega = 2.0 * std::numbers::pi_v<double> * frequency / sampleRate;
	const double coefficient = 2.0 * std::cos(omega);
	double previous = 0.0;
	double previousPrevious = 0.0;
	for (double sample : samples)
	{
		const double current = sample + coefficient * previous - previousPrevious;
		previousPrevious = previous;
		previous = current;
	}
	const double power = previousPrevious * previousPrevious + previous * previous
		- coefficient * previous * previousPrevious;
	return std::sqrt((std::max)(0.0, power));
}

template<typename Kernel, typename Reference>
void expectAirwindowsMatch(unsigned depth, const std::string& name)
{
	Kernel kernel(depth, kReferenceSeed);
	Reference reference(depth, kReferenceSeed);
	bool identical = true;
	for (unsigned i = 0; i < 20000; ++i)
	{
		const double t = static_cast<double>(i) / 48000.0;
		const double input = i < 16000
			? 0.31 * std::sin(2.0 * std::numbers::pi_v<double> * 997.0 * t)
				+ 0.17 * std::sin(2.0 * std::numbers::pi_v<double> * 3137.0 * t)
			: 1.0e-12 * std::sin(2.0 * std::numbers::pi_v<double> * 113.0 * t);
		const double actual = kernel.process(input);
		const double expected = reference.process(input);
		if (std::bit_cast<std::uint64_t>(actual)
			!= std::bit_cast<std::uint64_t>(expected))
		{
			identical = false;
			break;
		}
	}
	harness.expectTrue(identical, name + " remains bit-identical to the Airwindows double path");
}

// Whole numbers around every change of leading digit, then full-range noise,
// then exact zeros: the inputs that reach each way the kernels pick a digit.
std::vector<double> digitCoverageSignal(double scale)
{
	std::vector<double> samples;
	for (double power = 1.0; power <= scale; power *= 10.0)
	{
		for (int digit = 1; digit <= 9; ++digit)
		{
			for (double offset : {-1.5, -1.0, -0.5, 0.0, 0.5, 1.0})
			{
				const double value = (digit * power + offset) / scale;
				if (std::fabs(value) <= 0.9)
				{
					samples.push_back(value);
					samples.push_back(-value);
				}
			}
		}
	}
	std::uint32_t random = 0x2545f491U;
	for (unsigned i = 0; i < 60000; ++i)
	{
		random ^= random << 13;
		random ^= random >> 17;
		random ^= random << 5;
		// Seven levels, 20 dB apart, so low digits are as common as high ones.
		const double level = 0.9 * std::pow(10.0, -static_cast<double>(i % 7));
		samples.push_back(level * (2.0 * static_cast<double>(random) / kUint32Maximum - 1.0));
	}
	samples.insert(samples.end(), 5000, 0.0);
	return samples;
}

template<typename Kernel, typename Reference>
void expectAirwindowsMatchForEveryDigit(unsigned depth, const std::string& name)
{
	const std::vector<double> input = digitCoverageSignal(std::ldexp(1.0, static_cast<int>(depth) - 1));
	Kernel bySample(depth, kReferenceSeed);
	Kernel byBlock(depth, kReferenceSeed);
	Reference reference(depth, kReferenceSeed);
	std::vector<double> block = input;
	// Uneven blocks, in place, as the engine runs them.
	for (std::size_t start = 0; start < block.size(); start += 479)
	{
		byBlock.process(block.data() + start, block.data() + start,
			(std::min)(block.size() - start, std::size_t{479}));
	}
	std::size_t sampleMismatches = 0;
	std::size_t blockMismatches = 0;
	for (std::size_t i = 0; i < input.size(); ++i)
	{
		const std::uint64_t expected = std::bit_cast<std::uint64_t>(reference.process(input[i]));
		sampleMismatches += std::bit_cast<std::uint64_t>(bySample.process(input[i])) != expected;
		blockMismatches += std::bit_cast<std::uint64_t>(block[i]) != expected;
	}
	harness.expectEqual(sampleMismatches, std::size_t{0},
		name + " matches the Airwindows loop at every digit");
	harness.expectEqual(blockMismatches, std::size_t{0},
		name + " gives the same samples a block at a time");
}
}

TEST_CASE(HybridConvTests, testDitherCommandContract)
{
	expectCommand(L"TPDF", DitherAlgorithm::Tpdf, 0, L"TPDF auto");
	expectCommand(L"tPdF 8", DitherAlgorithm::Tpdf, 8, L"TPDF 8");
	expectCommand(L"NJAD auto", DitherAlgorithm::Njad, 0, L"NJAD auto");
	expectCommand(L"NotJustAnotherDither 16", DitherAlgorithm::Njad, 16, L"NJAD 16");
	expectCommand(L"naturalize 24", DitherAlgorithm::Naturalize, 24, L"Naturalize 24");
	expectCommand(L"NaturalizeDither 32", DitherAlgorithm::Naturalize, 32, L"Naturalize 32");
	expectCommand(L"Off", DitherAlgorithm::Off, 0, L"Off");
	expectCommand(L"oFf 24", DitherAlgorithm::Off, 24, L"Off");

	DitherCommand notDither;
	std::wstring error;
	harness.expectFalse(DitherCommand::parse(L"Preamp", L"TPDF 16", notDither, error),
		"Dither parser leaves other commands alone");

	expectMalformed(L"", DitherProblem::MissingAlgorithm);
	expectMalformed(L"Unknown", DitherProblem::UnknownAlgorithm);
	expectMalformed(L"TPDF 7", DitherProblem::DepthOutOfRange);
	expectMalformed(L"TPDF 33", DitherProblem::DepthOutOfRange);
	expectMalformed(L"TPDF 16.0", DitherProblem::DepthOutOfRange);
	expectMalformed(L"TPDF sixteen", DitherProblem::DepthOutOfRange);
	expectMalformed(L"Off invalid", DitherProblem::DepthOutOfRange);
	expectMalformed(L"NJAD 24 extra", DitherProblem::TooManyParts);
}

TEST_CASE(HybridConvTests, testDitherDepthResolution)
{
	DitherDepthDecision decision = resolveDitherDepth(8, 0);
	harness.expectEqual(decision.depth, 8U, "explicit 8-bit depth is used");
	decision = resolveDitherDepth(32, 16);
	harness.expectEqual(decision.depth, 32U, "explicit depth overrides the device depth");
	decision = resolveDitherDepth(0, 16);
	harness.expectEqual(decision.depth, 16U, "auto uses a valid device PCM depth");
	decision = resolveDitherDepth(0, 0);
	harness.expectEqual(decision.depth, 0U, "auto does nothing for float or unknown depth");
	harness.expectTrue(decision.reason
		== L"the device takes float samples or its depth is unknown",
		"auto's no-op decision has the settled reason");

	// Windows dithers shared-mode output it converts to 16 bits (PR #604).
	decision = resolveDitherDepth(0, 16, true);
	harness.expectEqual(decision.depth, 0U, "auto on a 16-bit shared-mode device leaves the dither to Windows");
	decision = resolveDitherDepth(24, 16, true);
	harness.expectEqual(decision.depth, 0U, "an explicit depth on a 16-bit shared-mode device is skipped too");
	harness.expectTrue(decision.reason
		== L"Windows already dithers when it converts shared-mode output to 16 bits",
		"the skip names the reason");
	decision = resolveDitherDepth(0, 24, true);
	harness.expectEqual(decision.depth, 24U, "a 24-bit shared-mode device is dithered");
	decision = resolveDitherDepth(0, 16, false);
	harness.expectEqual(decision.depth, 16U, "a 16-bit ASIO output is dithered");
}

TEST_CASE(HybridConvTests, testTpdfStatisticsAtPcmDepths)
{
	constexpr unsigned sampleCount = 100000;
	for (unsigned depth : {16U, 24U})
	{
		const double scale = std::ldexp(1.0, static_cast<int>(depth) - 1);
		dither::TpdfDitherKernel kernel(depth, 0x12345678U);
		double errorSum = 0.0;
		double errorSquareSum = 0.0;
		double maximumError = 0.0;
		bool allQuantized = true;
		for (unsigned i = 0; i < sampleCount; ++i)
		{
			const double input = -0.5 + static_cast<double>(i)
				/ static_cast<double>(sampleCount - 1);
			const double output = kernel.process(input);
			const double scaledOutput = output * scale;
			allQuantized = allQuantized
				&& scaledOutput == std::round(scaledOutput);
			const double errorLsb = (output - input) * scale;
			errorSum += errorLsb;
			errorSquareSum += errorLsb * errorLsb;
			maximumError = (std::max)(maximumError, std::fabs(errorLsb));
		}
		const double mean = errorSum / sampleCount;
		const double variance = errorSquareSum / sampleCount - mean * mean;
		harness.expectTrue(allQuantized, "TPDF output lies on the requested PCM grid");
		harness.expectTrue(std::fabs(mean) <= 0.02,
			"TPDF error mean stays within 0.02 LSB of zero");
		harness.expectTrue(variance >= 0.225 && variance <= 0.275,
			"TPDF error variance stays within 10 percent of 0.25 LSB squared");
		harness.expectTrue(maximumError <= 1.5,
			"TPDF error never exceeds 1.5 LSB");
	}
}

TEST_CASE(HybridConvTests, testTpdfSuppressesTruncationHarmonic)
{
	constexpr double sampleRate = 48000.0;
	constexpr unsigned sampleCount = 48000;
	constexpr double scale = 32768.0;
	constexpr double amplitude = 0.0001;
	dither::TpdfDitherKernel kernel(16, 0x87654321U);
	std::vector<double> dithered(sampleCount);
	std::vector<double> plain(sampleCount);
	for (unsigned i = 0; i < sampleCount; ++i)
	{
		const double input = amplitude * std::sin(2.0 * std::numbers::pi_v<double>
			* 1000.0 * static_cast<double>(i) / sampleRate);
		dithered[i] = kernel.process(input);
		plain[i] = std::round(input * scale) / scale;
	}
	const double ditheredThird = goertzelMagnitude(dithered, 3000.0, sampleRate);
	const double plainThird = goertzelMagnitude(plain, 3000.0, sampleRate);
	const double reductionDb = 20.0 * std::log10(plainThird / ditheredThird);
	harness.expectTrue(reductionDb >= 15.0,
		"TPDF lowers the 3 kHz truncation harmonic by at least 15 dB");
}

TEST_CASE(HybridConvTests, testAirwindowsPortsMatchDoublePaths)
{
	expectAirwindowsMatch<dither::NjadDitherKernel, ReferenceNjad>(24, "NJAD 24-bit");
	expectAirwindowsMatch<dither::NjadDitherKernel, ReferenceNjad>(16, "NJAD 16-bit");
	expectAirwindowsMatch<dither::NaturalizeDitherKernel, ReferenceNaturalize>(24,
		"Naturalize 24-bit");
	expectAirwindowsMatch<dither::NaturalizeDitherKernel, ReferenceNaturalize>(16,
		"Naturalize 16-bit with the scale substitution");
	for (unsigned depth : {8U, 16U, 24U, 32U})
	{
		const std::string suffix = " " + std::to_string(depth) + "-bit";
		expectAirwindowsMatchForEveryDigit<dither::NjadDitherKernel, ReferenceNjad>(
			depth, "NJAD" + suffix);
		expectAirwindowsMatchForEveryDigit<dither::NaturalizeDitherKernel, ReferenceNaturalize>(
			depth, "Naturalize" + suffix);
	}
}

TEST_CASE(HybridConvTests, testTpdfMatchesTheTextbookFormula)
{
	for (unsigned depth : {8U, 16U, 24U, 32U})
	{
		const double scale = std::ldexp(1.0, static_cast<int>(depth) - 1);
		std::vector<double> input = digitCoverageSignal(scale);
		input.insert(input.end(), {1.0, -1.0, 1.5, -1.5, 2.0, -2.0, 1.0e9, -1.0e9, 1.0e300, -1.0e300});
		dither::TpdfDitherKernel kernel(depth, kReferenceSeed);
		std::vector<double> output(input.size());
		kernel.process(output.data(), input.data(), input.size());
		std::uint32_t random = kReferenceSeed;
		const auto uniform = [&random] {
			random ^= random << 13;
			random ^= random >> 17;
			random ^= random << 5;
			return std::ldexp(static_cast<double>(random), -32);
		};
		std::size_t mismatches = 0;
		for (std::size_t i = 0; i < input.size(); ++i)
		{
			const double first = uniform();
			const double second = uniform();
			const double expected = (std::clamp)(
				std::round(input[i] * scale + first - second) / scale,
				-1.0, (scale - 1.0) / scale);
			mismatches += output[i] != expected;
		}
		harness.expectEqual(mismatches, std::size_t{0},
			"TPDF is round(x * S + u1 - u2) / S, clamped, at " + std::to_string(depth) + " bits");
	}
}

TEST_CASE(HybridConvTests, testDitherLeavesSilentChannelsAlone)
{
	// Issue #696: an interface with 20 outputs plays on six of them. The rest
	// carried dither noise and cost as much as the ones with sound.
	constexpr unsigned frameCount = 64;
	for (DitherAlgorithm algorithm : {DitherAlgorithm::Tpdf,
		DitherAlgorithm::Njad, DitherAlgorithm::Naturalize})
	{
		DitherFilter alone(algorithm, 24, 1);
		alone.initialize(48000.0f, frameCount, {L"L"});
		DitherFilter filter(algorithm, 24, 3);
		filter.initialize(48000.0f, frameCount, {L"L", L"R", L"C"});

		std::array<double, frameCount> loud = {};
		for (unsigned i = 0; i < frameCount; ++i)
			loud[i] = 0.25 * std::sin(0.1 * i);
		std::array<double, frameCount> silent = {};
		std::array<double, frameCount> quiet;
		quiet.fill(9.0e-7);
		std::array<double, frameCount> expected = {};
		std::array<std::array<double, frameCount>, 3> output;
		for (std::array<double, frameCount>& channel : output)
			channel.fill(1.0);

		double* aloneInputs[] = {loud.data()};
		double* aloneOutputs[] = {expected.data()};
		alone.process(aloneOutputs, aloneInputs, frameCount);
		double* inputs[] = {loud.data(), silent.data(), quiet.data()};
		double* outputs[] = {output[0].data(), output[1].data(), output[2].data()};
		filter.process(outputs, inputs, frameCount);

		harness.expectTrue(output[0] == expected,
			"a silent neighbour does not change a channel with sound");
		harness.expectTrue(output[1] == silent,
			"a channel of exact zeros stays exact zero while another plays");
		harness.expectTrue(std::any_of(output[2].begin(), output[2].end(),
			[](double sample) {return sample != 0.0;}),
			"a quiet channel is still dithered while another plays");

		// The silent channel starts to play: it goes on as if it began here.
		DitherFilter fresh(algorithm, 24, 3);
		fresh.initialize(48000.0f, frameCount, {L"L", L"R", L"C"});
		double* resumedInputs[] = {loud.data(), loud.data(), silent.data()};
		filter.process(outputs, resumedInputs, frameCount);
		std::array<std::array<double, frameCount>, 3> freshOutput = {};
		double* freshOutputs[] = {freshOutput[0].data(), freshOutput[1].data(), freshOutput[2].data()};
		fresh.process(freshOutputs, resumedInputs, frameCount);
		harness.expectTrue(output[1] == freshOutput[1],
			"silent blocks leave no trace in the channel's dither state");
		harness.expectTrue(output[2] == silent,
			"a channel that falls silent becomes exact zero at once");
	}
}

TEST_CASE(HybridConvTests, testDitherOutputsExactSilenceAtMinus120Dbfs)
{
	DitherFilter filter(DitherAlgorithm::Tpdf, 24, 1);
	filter.initialize(48000.0f, 2, {L"L"});
	double input[] = {1e-6, -1e-6};
	double output[] = {1.0, 1.0};
	double* inputs[] = {input};
	double* outputs[] = {output};
	filter.process(outputs, inputs, 2);
	harness.expectEqual(output[0], 0.0, "positive threshold sample becomes exact zero");
	harness.expectEqual(output[1], 0.0, "negative threshold sample becomes exact zero");
}

TEST_CASE(HybridConvTests, testDitherSilenceAndRestart)
{
	for (DitherAlgorithm algorithm : {DitherAlgorithm::Tpdf,
		DitherAlgorithm::Njad, DitherAlgorithm::Naturalize})
	{
		DitherFilter filter(algorithm, 16, 1);
		filter.initialize(48000.0f, 8, {L"L"});
		std::array<double, 8> input = {};
		std::array<double, 8> output;
		output.fill(1.0);
		double* inputs[] = {input.data()};
		double* outputs[] = {output.data()};
		filter.process(outputs, inputs, static_cast<unsigned>(input.size()));
		harness.expectTrue(std::all_of(output.begin(), output.end(),
			[](double sample) {return sample == 0.0;}),
			"an exactly silent block remains exact zero");

		input.fill(9.0e-7);
		output.fill(1.0);
		filter.process(outputs, inputs, static_cast<unsigned>(input.size()));
		harness.expectTrue(std::all_of(output.begin(), output.end(),
			[](double sample) {return sample == 0.0;}),
			"a block below the tail beacon threshold becomes exact zero");

		input.fill(0.25);
		output.fill(0.0);
		filter.process(outputs, inputs, static_cast<unsigned>(input.size()));
		harness.expectTrue(std::any_of(output.begin(), output.end(),
			[](double sample) {return sample != 0.0;}),
			"the next audible block is processed normally");
	}
}

TEST_CASE(HybridConvTests, testDitherSurvivesNonFiniteInput)
{
	// Codex review of PR #606: infinity used to spin the Benford loops forever.
	for (unsigned depth : {16U, 24U})
	{
		const double scale = std::ldexp(1.0, static_cast<int>(depth) - 1);
		const double maximum = (scale - 1.0) / scale;
		dither::TpdfDitherKernel tpdf(depth, 0x12345678U);
		dither::NjadDitherKernel njad(depth, 0x12345678U);
		dither::NaturalizeDitherKernel naturalize(depth, 0x12345678U);
		const double inputs[] = {
			std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
			std::numeric_limits<double>::quiet_NaN(), 1.0e308, -1.0e308, 0.25
		};
		for (double input : inputs)
		{
			const double outputs[] = {
				tpdf.process(input), njad.process(input), naturalize.process(input)
			};
			for (double output : outputs)
			{
				harness.expectTrue(std::isfinite(output) && output >= -1.0 && output <= maximum,
					"a non-finite or huge input gives a finite in-range output");
				harness.expectTrue(output * scale == std::round(output * scale),
					"the output stays on the PCM grid");
			}
		}
		// The error feedback did not keep a NaN: a quiet sample comes back near itself.
		const double quiet = 100.0 / scale;
		harness.expectTrue(std::fabs(njad.process(quiet) - quiet) <= 4.0 / scale,
			"NJAD recovers after non-finite input");
	}
}

TEST_CASE(HybridConvTests, testDitherClampsFullScale)
{
	constexpr double scale = 32768.0;
	constexpr double maximum = (scale - 1.0) / scale;
	dither::TpdfDitherKernel tpdf(16, 0x12345678U);
	dither::NjadDitherKernel njad(16, 0x12345678U);
	dither::NaturalizeDitherKernel naturalize(16, 0x12345678U);
	for (double input : {-2.0, -1.0, 1.0, 2.0})
	{
		const double outputs[] = {
			tpdf.process(input), njad.process(input), naturalize.process(input)
		};
		for (double output : outputs)
		{
			harness.expectTrue(output >= -1.0 && output <= maximum,
				"every dither kernel clamps to the signed PCM range");
			harness.expectTrue(output * scale == std::round(output * scale),
				"clamped output remains on the PCM grid");
		}
	}
}
