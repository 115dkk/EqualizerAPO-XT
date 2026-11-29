/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

#include "asio/RateConverter.h"
#include "../TestHarness.h"

namespace
{
	using eapo::asio::RateConverter;
	constexpr double pi = 3.1415926535897932384626433832795;
	test::HarnessAccess harness;

	struct RatePair
	{
		uint32_t inputRate;
		uint32_t outputRate;
	};

	constexpr RatePair ratePairs[] = {
		{44100, 48000},
		{48000, 44100},
		{44100, 96000},
		{96000, 44100},
		{44100, 192000},
		{192000, 44100},
		{44100, 88200},
		{48000, 96000},
		{96000, 48000},
	};

	std::string pairName(const RatePair& pair)
	{
		return std::to_string(pair.inputRate) + " -> " + std::to_string(pair.outputRate);
	}

	double decibels(double ratio)
	{
		return ratio > 0.0 ? 20.0 * std::log10(ratio)
			: -(std::numeric_limits<double>::infinity)();
	}

	struct ToneRender
	{
		std::vector<double> output;
		uint32_t settled = 0;
		uint32_t measured = 0;
	};

	ToneRender renderTone(const RatePair& pair, double frequency, double amplitude)
	{
		RateConverter converter;
		converter.prepare(1, pair.inputRate, pair.outputRate, 1);
		const double ratio = static_cast<double>(pair.outputRate) / pair.inputRate;
		const uint32_t settled = static_cast<uint32_t>(std::ceil(
			4.0 * converter.tapsPerPhase() * (std::max)(1.0, ratio)));
	#ifdef __SANITIZE_ADDRESS__
		const uint32_t measured = pair.outputRate / 5u;
	#else
		const uint32_t measured = pair.outputRate / 2u;
	#endif
		const uint64_t requiredOutput = static_cast<uint64_t>(settled) + measured + 2u;
		const uint32_t inputFrames = static_cast<uint32_t>((requiredOutput * pair.inputRate
			+ pair.outputRate - 1u) / pair.outputRate + 1u);
		converter.prepare(1, pair.inputRate, pair.outputRate, inputFrames);

		std::vector<double> input(inputFrames);
		for (uint32_t frame = 0; frame < inputFrames; frame++)
		{
			input[frame] = amplitude * std::sin(2.0 * pi * frequency * frame
				/ static_cast<double>(pair.inputRate));
		}
		const double* inputPlanes[] = {input.data()};
		ToneRender rendered;
		rendered.output.resize(converter.outputFramesFor(inputFrames));
		double* outputPlanes[] = {rendered.output.data()};
		const uint32_t produced = converter.process(inputPlanes, inputFrames, outputPlanes);
		rendered.output.resize(produced);
		rendered.settled = settled;
		rendered.measured = measured;
		harness.require(static_cast<uint64_t>(settled) + measured <= produced,
			pairName(pair) + " tone render contains its settled measurement interval");
		return rendered;
	}

	struct SineFit
	{
		double sine = 0.0;
		double cosine = 0.0;
		double amplitude = 0.0;
		double residualRatio = 0.0;
	};

	SineFit fitSine(const ToneRender& rendered, double outputRate, double frequency)
	{
		double sineSquare = 0.0;
		double cosineSquare = 0.0;
		double sineCosine = 0.0;
		double sineProjection = 0.0;
		double cosineProjection = 0.0;
		const uint32_t end = rendered.settled + rendered.measured;
		for (uint32_t frame = rendered.settled; frame < end; frame++)
		{
			const double angle = 2.0 * pi * frequency * frame / outputRate;
			const double sine = std::sin(angle);
			const double cosine = std::cos(angle);
			const double sample = rendered.output[frame];
			sineSquare += sine * sine;
			cosineSquare += cosine * cosine;
			sineCosine += sine * cosine;
			sineProjection += sample * sine;
			cosineProjection += sample * cosine;
		}
		const double determinant = sineSquare * cosineSquare - sineCosine * sineCosine;
		SineFit fit;
		fit.sine = (sineProjection * cosineSquare - cosineProjection * sineCosine) / determinant;
		fit.cosine = (cosineProjection * sineSquare - sineProjection * sineCosine) / determinant;
		fit.amplitude = std::sqrt(fit.sine * fit.sine + fit.cosine * fit.cosine);
		double residualEnergy = 0.0;
		double fittedEnergy = 0.0;
		for (uint32_t frame = rendered.settled; frame < end; frame++)
		{
			const double angle = 2.0 * pi * frequency * frame / outputRate;
			const double fitted = fit.sine * std::sin(angle) + fit.cosine * std::cos(angle);
			const double residual = rendered.output[frame] - fitted;
			residualEnergy += residual * residual;
			fittedEnergy += fitted * fitted;
		}
		fit.residualRatio = std::sqrt(residualEnergy / fittedEnergy);
		return fit;
	}

	std::array<double, 4> fitTwoFrequencies(const ToneRender& rendered, double outputRate,
		double firstFrequency, double secondFrequency)
	{
		double matrix[4][5] = {};
		const uint32_t end = rendered.settled + rendered.measured;
		for (uint32_t frame = rendered.settled; frame < end; frame++)
		{
			const double firstAngle = 2.0 * pi * firstFrequency * frame / outputRate;
			const double secondAngle = 2.0 * pi * secondFrequency * frame / outputRate;
			const double basis[4] = {
				std::sin(firstAngle), std::cos(firstAngle),
				std::sin(secondAngle), std::cos(secondAngle)
			};
			for (uint32_t row = 0; row < 4; row++)
			{
				for (uint32_t column = 0; column < 4; column++)
					matrix[row][column] += basis[row] * basis[column];
				matrix[row][4] += basis[row] * rendered.output[frame];
			}
		}
		for (uint32_t column = 0; column < 4; column++)
		{
			uint32_t pivot = column;
			for (uint32_t row = column + 1u; row < 4; row++)
			{
				if (std::abs(matrix[row][column]) > std::abs(matrix[pivot][column]))
					pivot = row;
			}
			for (uint32_t element = column; element < 5; element++)
				std::swap(matrix[column][element], matrix[pivot][element]);
			const double scale = matrix[column][column];
			for (uint32_t element = column; element < 5; element++)
				matrix[column][element] /= scale;
			for (uint32_t row = 0; row < 4; row++)
			{
				if (row == column)
					continue;
				const double factor = matrix[row][column];
				for (uint32_t element = column; element < 5; element++)
					matrix[row][element] -= factor * matrix[column][element];
			}
		}
		return {matrix[0][4], matrix[1][4], matrix[2][4], matrix[3][4]};
	}

	double wholeOutputDb(const ToneRender& rendered, double inputAmplitude)
	{
		double energy = 0.0;
		const uint32_t end = rendered.settled + rendered.measured;
		for (uint32_t frame = rendered.settled; frame < end; frame++)
			energy += rendered.output[frame] * rendered.output[frame];
		const double outputRms = std::sqrt(energy / rendered.measured);
		return decibels(outputRms / (inputAmplitude / std::sqrt(2.0)));
	}

	struct ResponseFigures
	{
		double worstGainDb = 0.0;
		double worstPurityDb = -(std::numeric_limits<double>::infinity)();
		double worstStopbandDb = -(std::numeric_limits<double>::infinity)();
		bool measuredStopband = false;
	};

	ResponseFigures checkResponse(const RatePair& pair)
	{
		constexpr double amplitude = 0.5;
		const double lowRate = static_cast<double>((std::min)(pair.inputRate, pair.outputRate));
		const double frequencies[] = {
			1000.0,
			10000.0,
			0.99 * RateConverter::passbandEnd * lowRate * 0.5,
		};
		ResponseFigures figures;
		for (double frequency : frequencies)
		{
			const ToneRender rendered = renderTone(pair, frequency, amplitude);
			const SineFit fit = fitSine(rendered, pair.outputRate, frequency);
			const double gainDb = decibels(fit.amplitude / amplitude);
			const double purityDb = decibels(fit.residualRatio);
			figures.worstGainDb = (std::max)(figures.worstGainDb, std::abs(gainDb));
			figures.worstPurityDb = (std::max)(figures.worstPurityDb, purityDb);
			harness.expect(std::abs(gainDb) < 0.0005,
				pairName(pair) + " passband gain at " + std::to_string(frequency) + " Hz is within 0.0005 dB");
			harness.expect(purityDb < -140.0,
				pairName(pair) + " residual at " + std::to_string(frequency) + " Hz is below -140 dB");
		}

		if (pair.outputRate < pair.inputRate)
		{
			const double stopFrequencies[] = {
				1.05 * pair.outputRate * 0.5,
				0.9 * pair.inputRate * 0.5,
			};
			for (double frequency : stopFrequencies)
			{
				if (frequency <= pair.outputRate * 0.5 || frequency >= pair.inputRate * 0.5)
					continue;
				const ToneRender rendered = renderTone(pair, frequency, amplitude);
				const double stopbandDb = wholeOutputDb(rendered, amplitude);
				figures.worstStopbandDb = (std::max)(figures.worstStopbandDb, stopbandDb);
				figures.measuredStopband = true;
				harness.expect(stopbandDb < -140.0,
					pairName(pair) + " stopband output at " + std::to_string(frequency) + " Hz is below -140 dB");
			}
		}
		else
		{
			const double frequency = 0.99 * RateConverter::passbandEnd * pair.inputRate * 0.5;
			const double imageFrequency = pair.inputRate - frequency;
			if (imageFrequency < pair.outputRate * 0.5)
			{
				const ToneRender rendered = renderTone(pair, frequency, amplitude);
				const std::array<double, 4> fit = fitTwoFrequencies(rendered, pair.outputRate,
					frequency, imageFrequency);
				const double imageAmplitude = std::sqrt(fit[2] * fit[2] + fit[3] * fit[3]);
				const double imageDb = decibels(imageAmplitude / amplitude);
				figures.worstStopbandDb = imageDb;
				figures.measuredStopband = true;
				harness.expect(imageDb < -145.0,
					pairName(pair) + " first image is below -145 dB");
			}
		}
		return figures;
	}

	void checkDelayForPair(const RatePair& pair)
	{
		const ToneRender first = renderTone(pair, 997.0, 0.5);
		const ToneRender second = renderTone(pair, 1003.0, 0.5);
		const SineFit firstFit = fitSine(first, pair.outputRate, 997.0);
		const SineFit secondFit = fitSine(second, pair.outputRate, 1003.0);
		double phaseDifference = std::atan2(secondFit.cosine, secondFit.sine)
			- std::atan2(firstFit.cosine, firstFit.sine);
		while (phaseDifference > pi)
			phaseDifference -= 2.0 * pi;
		while (phaseDifference <= -pi)
			phaseDifference += 2.0 * pi;
		const double measuredDelay = -phaseDifference / (2.0 * pi * (1003.0 - 997.0));
		RateConverter converter;
		converter.prepare(1, pair.inputRate, pair.outputRate, 4096);
		harness.expectNear(measuredDelay, converter.delaySeconds(), 1.0e-9,
			pairName(pair) + " phase slope gives the declared delay");

		constexpr uint32_t impulseFrame = 1000;
		const uint32_t inputFrames = impulseFrame + converter.tapsPerPhase() + 16u;
		converter.prepare(1, pair.inputRate, pair.outputRate, inputFrames);
		std::vector<double> input(inputFrames, 0.0);
		input[impulseFrame] = 1.0;
		const double* inputPlanes[] = {input.data()};
		std::vector<double> output(converter.outputFramesFor(inputFrames));
		double* outputPlanes[] = {output.data()};
		converter.process(inputPlanes, inputFrames, outputPlanes);
		size_t peak = 0;
		for (size_t frame = 1; frame < output.size(); frame++)
		{
			if (std::abs(output[frame]) > std::abs(output[peak]))
				peak = frame;
		}
		const double expectedPeak = (impulseFrame + converter.delayInputFrames())
			* pair.outputRate / pair.inputRate;
		harness.expect(std::abs(static_cast<double>(peak) - expectedPeak) <= 0.5 + 1.0e-12,
			pairName(pair) + " impulse peak is at the output frame nearest the declared centre");
	}

	struct ConvertedSignal
	{
		std::array<std::vector<double>, 2> channels;
	};

	enum class BlockPattern
	{
		Whole,
		One,
		Seven,
		FourFortyOne,
		FiveTwelve,
		Random,
	};

	uint32_t nextLcg(uint32_t& state)
	{
		state = state * 1664525u + 1013904223u;
		return state;
	}

	ConvertedSignal convertInBlocks(const std::array<std::vector<double>, 2>& input,
		BlockPattern pattern)
	{
		const uint32_t totalFrames = static_cast<uint32_t>(input[0].size());
		RateConverter converter;
		converter.prepare(2, 44100.0, 48000.0, totalFrames);
		const uint32_t totalOutput = static_cast<uint32_t>((static_cast<uint64_t>(totalFrames) * 160u + 146u) / 147u);
		ConvertedSignal converted;
		converted.channels[0].resize(totalOutput);
		converted.channels[1].resize(totalOutput);
		uint32_t consumed = 0;
		uint32_t produced = 0;
		uint32_t randomState = 0x51f15eedu;
		while (consumed < totalFrames)
		{
			uint32_t requested = totalFrames - consumed;
			switch (pattern)
			{
			case BlockPattern::Whole:
				break;
			case BlockPattern::One:
				requested = 1;
				break;
			case BlockPattern::Seven:
				requested = 7;
				break;
			case BlockPattern::FourFortyOne:
				requested = 441;
				break;
			case BlockPattern::FiveTwelve:
				requested = 512;
				break;
			case BlockPattern::Random:
				requested = nextLcg(randomState) % 600u + 1u;
				break;
			}
			const uint32_t block = (std::min)(requested, totalFrames - consumed);
			const uint32_t expected = converter.outputFramesFor(block);
			const double* inputPlanes[] = {
				input[0].data() + consumed,
				input[1].data() + consumed,
			};
			double* outputPlanes[] = {
				converted.channels[0].data() + produced,
				converted.channels[1].data() + produced,
			};
			const uint32_t actual = converter.process(inputPlanes, block, outputPlanes);
			harness.expectEqual(actual, expected, "process returns the count asked just before the block");
			harness.expect(actual <= converter.maxOutputFrames(), "a block never exceeds maxOutputFrames");
			consumed += block;
			produced += actual;
		}
		harness.requireEqual(produced, totalOutput, "all block patterns produce the same total frame count");
		return converted;
	}

	bool sameBits(const std::vector<double>& left, const std::vector<double>& right)
	{
		return left.size() == right.size()
			&& std::memcmp(left.data(), right.data(), left.size() * sizeof(double)) == 0;
	}

	bool prepareThrows(uint32_t channels, double inputRate, double outputRate, uint32_t frames)
	{
		RateConverter converter;
		try
		{
			converter.prepare(channels, inputRate, outputRate, frames);
		}
		catch (const std::invalid_argument&)
		{
			return true;
		}
		catch (...)
		{
			return false;
		}
		return false;
	}
}

TEST_CASE(RateConverterTests, testPassbandPurityAndStopband)
{
	for (const RatePair& pair : ratePairs)
	{
		RateConverter converter;
		converter.prepare(1, pair.inputRate, pair.outputRate, pair.inputRate);
		const ResponseFigures figures = checkResponse(pair);
		if (figures.measuredStopband)
		{
			std::printf("RateConverter %u -> %u: L=%u M=%u taps=%u delay=%.12f frames (%.12f ms), A=%.9f dB B=%.9f dB C=%.9f dB\n",
				pair.inputRate, pair.outputRate, converter.phases(), pair.inputRate / std::gcd(pair.inputRate, pair.outputRate),
				converter.tapsPerPhase(), converter.delayInputFrames(), converter.delaySeconds() * 1000.0,
				figures.worstGainDb, figures.worstPurityDb, figures.worstStopbandDb);
		}
		else
		{
			std::printf("RateConverter %u -> %u: L=%u M=%u taps=%u delay=%.12f frames (%.12f ms), A=%.9f dB B=%.9f dB C=skipped\n",
				pair.inputRate, pair.outputRate, converter.phases(), pair.inputRate / std::gcd(pair.inputRate, pair.outputRate),
				converter.tapsPerPhase(), converter.delayInputFrames(), converter.delaySeconds() * 1000.0,
				figures.worstGainDb, figures.worstPurityDb);
		}
	}
}

TEST_CASE(RateConverterTests, testDeclaredDelayMatchesPhaseAndImpulse)
{
	for (const RatePair& pair : ratePairs)
		checkDelayForPair(pair);

	const RatePair pair{44100, 88200};
	RateConverter converter;
	constexpr uint32_t impulseFrame = 1000;
	converter.prepare(1, pair.inputRate, pair.outputRate, 1500);
	std::vector<double> input(1500, 0.0);
	input[impulseFrame] = 1.0;
	const double* inputPlanes[] = {input.data()};
	std::vector<double> output(converter.outputFramesFor(static_cast<uint32_t>(input.size())));
	double* outputPlanes[] = {output.data()};
	converter.process(inputPlanes, static_cast<uint32_t>(input.size()), outputPlanes);
	const double centre = (impulseFrame + converter.delayInputFrames()) * 2.0;
	const uint32_t leftCentre = static_cast<uint32_t>(std::floor(centre));
	const uint32_t rightCentre = leftCentre + 1u;
	bool symmetric = true;
	for (uint32_t distance = 0; distance <= 213u; distance++)
	{
		const double left = output[leftCentre - distance];
		const double right = output[rightCentre + distance];
		const double scale = (std::max)(std::abs(left), std::abs(right));
		if (scale == 0.0 ? left != right : std::abs(left - right) > 1.0e-15 * scale)
			symmetric = false;
	}
	harness.expect(symmetric, "44100 -> 88200 impulse response is symmetric about its half-frame centre");
}

TEST_CASE(RateConverterTests, testBlockBoundariesDoNotChangeBits)
{
	constexpr uint32_t frames = 20000;
	std::array<std::vector<double>, 2> input = {
		std::vector<double>(frames), std::vector<double>(frames)};
	uint32_t signalState = 0x13579bdfu;
	for (uint32_t frame = 0; frame < frames; frame++)
	{
		for (uint32_t channel = 0; channel < 2; channel++)
		{
			const uint32_t random = nextLcg(signalState);
			input[channel][frame] = static_cast<double>(random) * (2.0 / 4294967295.0) - 1.0;
		}
	}
	const ConvertedSignal whole = convertInBlocks(input, BlockPattern::Whole);
	const BlockPattern patterns[] = {
		BlockPattern::One,
		BlockPattern::Seven,
		BlockPattern::FourFortyOne,
		BlockPattern::FiveTwelve,
		BlockPattern::Random,
	};
	for (BlockPattern pattern : patterns)
	{
		const ConvertedSignal blocked = convertInBlocks(input, pattern);
		for (uint32_t channel = 0; channel < 2; channel++)
			harness.expect(sameBits(blocked.channels[channel], whole.channels[channel]),
				"every block pattern is bit-identical on channel " + std::to_string(channel));
	}

	RateConverter exact;
	constexpr uint32_t exactInputFrames = 147u * 300u;
	constexpr uint32_t exactOutputFrames = 160u * 300u;
	exact.prepare(1, 44100.0, 48000.0, exactInputFrames);
	std::vector<double> exactInput(exactInputFrames, 0.0);
	std::vector<double> exactOutput(exactOutputFrames);
	const double* exactInputPlanes[] = {exactInput.data()};
	double* exactOutputPlanes[] = {exactOutput.data()};
	harness.expectEqual(exact.outputFramesFor(exactInputFrames), exactOutputFrames,
		"147 * 300 input frames predict exactly 160 * 300 output frames");
	harness.expectEqual(exact.process(exactInputPlanes, exactInputFrames, exactOutputPlanes), exactOutputFrames,
		"feeding 147 * 300 input frames produces exactly 160 * 300 output frames");
}

TEST_CASE(RateConverterTests, testDcGainIsUnityAfterWarmup)
{
	const RatePair pairs[] = {{44100, 48000}, {48000, 44100}};
	for (const RatePair& pair : pairs)
	{
		RateConverter converter;
		converter.prepare(1, pair.inputRate, pair.outputRate, 10000);
		std::vector<double> input(10000, 0.25);
		const double* inputPlanes[] = {input.data()};
		std::vector<double> output(converter.outputFramesFor(static_cast<uint32_t>(input.size())));
		double* outputPlanes[] = {output.data()};
		converter.process(inputPlanes, static_cast<uint32_t>(input.size()), outputPlanes);
		const double ratio = static_cast<double>(pair.outputRate) / pair.inputRate;
		const uint32_t settled = static_cast<uint32_t>(std::ceil(
			4.0 * converter.tapsPerPhase() * (std::max)(1.0, ratio)));
		bool constant = true;
		for (size_t frame = settled; frame < output.size(); frame++)
			constant = constant && std::abs(output[frame] - 0.25) <= 1.0e-13;
		harness.expect(constant, pairName(pair) + " preserves 0.25 DC after warm-up");
	}
}

TEST_CASE(RateConverterTests, testSupportsAndPrepareValidation)
{
	const double nan = (std::numeric_limits<double>::quiet_NaN)();
	const double infinity = (std::numeric_limits<double>::infinity)();
	const std::array<std::array<double, 2>, 8> invalidRates = {{
		{{44100.0, 44100.0}},
		{{0.0, 48000.0}},
		{{-44100.0, 48000.0}},
		{{nan, 48000.0}},
		{{44100.0, infinity}},
		{{44100.5, 48000.0}},
		{{44100.0, 48000.5}},
		{{44100.0, 48001.0}},
	}};
	for (const std::array<double, 2>& rates : invalidRates)
	{
		harness.expectFalse(RateConverter::supports(rates[0], rates[1]),
			"supports refuses invalid or oversized rates");
		harness.expect(prepareThrows(1, rates[0], rates[1], 512),
			"prepare throws invalid_argument for rates supports refuses");
	}
	harness.expect(prepareThrows(0, 44100.0, 48000.0, 512),
		"prepare rejects zero channels");
	harness.expect(prepareThrows(1, 44100.0, 48000.0, 0),
		"prepare rejects zero maximum input frames");

	RateConverter changed;
	RateConverter untouched;
	changed.prepare(1, 44100.0, 48000.0, 1024);
	untouched.prepare(1, 44100.0, 48000.0, 1024);
	std::vector<double> prefix(73);
	std::vector<double> suffix(211);
	for (size_t frame = 0; frame < prefix.size(); frame++)
		prefix[frame] = std::sin(0.13 * static_cast<double>(frame));
	for (size_t frame = 0; frame < suffix.size(); frame++)
		suffix[frame] = std::cos(0.17 * static_cast<double>(frame));
	const double* prefixPlanes[] = {prefix.data()};
	std::vector<double> changedPrefix(changed.outputFramesFor(static_cast<uint32_t>(prefix.size())));
	std::vector<double> untouchedPrefix(untouched.outputFramesFor(static_cast<uint32_t>(prefix.size())));
	double* changedPrefixPlanes[] = {changedPrefix.data()};
	double* untouchedPrefixPlanes[] = {untouchedPrefix.data()};
	changed.process(prefixPlanes, static_cast<uint32_t>(prefix.size()), changedPrefixPlanes);
	untouched.process(prefixPlanes, static_cast<uint32_t>(prefix.size()), untouchedPrefixPlanes);
	harness.expectEqual(changed.process(nullptr, 0, nullptr), 0u,
		"a zero-frame process call returns zero");
	try
	{
		changed.prepare(1, 44100.0, 48001.0, 1024);
	}
	catch (const std::invalid_argument&)
	{
	}
	const double* suffixPlanes[] = {suffix.data()};
	std::vector<double> changedSuffix(changed.outputFramesFor(static_cast<uint32_t>(suffix.size())));
	std::vector<double> untouchedSuffix(untouched.outputFramesFor(static_cast<uint32_t>(suffix.size())));
	double* changedSuffixPlanes[] = {changedSuffix.data()};
	double* untouchedSuffixPlanes[] = {untouchedSuffix.data()};
	changed.process(suffixPlanes, static_cast<uint32_t>(suffix.size()), changedSuffixPlanes);
	untouched.process(suffixPlanes, static_cast<uint32_t>(suffix.size()), untouchedSuffixPlanes);
	harness.expect(sameBits(changedSuffix, untouchedSuffix),
		"a throwing prepare leaves coefficients, history and phase unchanged");

	RateConverter unprepared;
	double sample = 1.0;
	const double* inputPlanes[] = {&sample};
	double result = 2.0;
	double* outputPlanes[] = {&result};
	harness.expectEqual(unprepared.process(inputPlanes, 1, outputPlanes), 0u,
		"process before prepare returns zero");
}

TEST_CASE(RateConverterTests, testResetMatchesFreshConverter)
{
	RateConverter resetConverter;
	RateConverter freshConverter;
	resetConverter.prepare(1, 48000.0, 44100.0, 1024);
	freshConverter.prepare(1, 48000.0, 44100.0, 1024);
	std::vector<double> prefix(317, 0.75);
	const double* prefixPlanes[] = {prefix.data()};
	std::vector<double> prefixOutput(resetConverter.outputFramesFor(static_cast<uint32_t>(prefix.size())));
	double* prefixOutputPlanes[] = {prefixOutput.data()};
	resetConverter.process(prefixPlanes, static_cast<uint32_t>(prefix.size()), prefixOutputPlanes);
	resetConverter.reset();
	std::vector<double> input(509);
	for (size_t frame = 0; frame < input.size(); frame++)
		input[frame] = std::sin(0.071 * static_cast<double>(frame));
	const double* inputPlanes[] = {input.data()};
	std::vector<double> resetOutput(resetConverter.outputFramesFor(static_cast<uint32_t>(input.size())));
	std::vector<double> freshOutput(freshConverter.outputFramesFor(static_cast<uint32_t>(input.size())));
	double* resetPlanes[] = {resetOutput.data()};
	double* freshPlanes[] = {freshOutput.data()};
	resetConverter.process(inputPlanes, static_cast<uint32_t>(input.size()), resetPlanes);
	freshConverter.process(inputPlanes, static_cast<uint32_t>(input.size()), freshPlanes);
	harness.expect(sameBits(resetOutput, freshOutput), "reset restores fresh history and phase bit for bit");
}

TEST_CASE(RateConverterTests, testNullPlanesBehaveAsDocumented)
{
	constexpr uint32_t frames = 700;
	std::vector<double> signal(frames);
	std::vector<double> zeros(frames, 0.0);
	for (uint32_t frame = 0; frame < frames; frame++)
		signal[frame] = std::sin(0.03 * frame);

	RateConverter nullInput;
	RateConverter zeroInput;
	nullInput.prepare(2, 44100.0, 48000.0, frames);
	zeroInput.prepare(2, 44100.0, 48000.0, frames);
	const double* nullInputPlanes[] = {signal.data(), nullptr};
	const double* zeroInputPlanes[] = {signal.data(), zeros.data()};
	const uint32_t outputFrames = nullInput.outputFramesFor(frames);
	std::array<std::vector<double>, 2> nullOutput = {
		std::vector<double>(outputFrames), std::vector<double>(outputFrames)};
	std::array<std::vector<double>, 2> zeroOutput = {
		std::vector<double>(outputFrames), std::vector<double>(outputFrames)};
	double* nullOutputPlanes[] = {nullOutput[0].data(), nullOutput[1].data()};
	double* zeroOutputPlanes[] = {zeroOutput[0].data(), zeroOutput[1].data()};
	nullInput.process(nullInputPlanes, frames, nullOutputPlanes);
	zeroInput.process(zeroInputPlanes, frames, zeroOutputPlanes);
	harness.expect(sameBits(nullOutput[0], zeroOutput[0]),
		"a null input plane does not change another channel");
	harness.expect(sameBits(nullOutput[1], zeroOutput[1]),
		"a null input plane is bit-identical to explicit zeros");

	RateConverter allOutputs;
	RateConverter skippedOutput;
	allOutputs.prepare(2, 44100.0, 48000.0, frames);
	skippedOutput.prepare(2, 44100.0, 48000.0, frames);
	const double* bothInputPlanes[] = {signal.data(), signal.data()};
	std::array<std::vector<double>, 2> allOutput = {
		std::vector<double>(outputFrames), std::vector<double>(outputFrames)};
	std::vector<double> keptOutput(outputFrames);
	double* allOutputPlanes[] = {allOutput[0].data(), allOutput[1].data()};
	double* skippedOutputPlanes[] = {nullptr, keptOutput.data()};
	allOutputs.process(bothInputPlanes, frames, allOutputPlanes);
	skippedOutput.process(bothInputPlanes, frames, skippedOutputPlanes);
	harness.expect(sameBits(keptOutput, allOutput[1]),
		"a null output plane leaves another channel bit-identical");

	std::vector<double> continuation(31, 0.125);
	const double* continuationPlanes[] = {continuation.data(), continuation.data()};
	std::array<std::vector<double>, 2> allContinuation = {
		std::vector<double>(allOutputs.outputFramesFor(static_cast<uint32_t>(continuation.size()))),
		std::vector<double>(allOutputs.outputFramesFor(static_cast<uint32_t>(continuation.size())))};
	std::vector<double> keptContinuation(skippedOutput.outputFramesFor(static_cast<uint32_t>(continuation.size())));
	double* allContinuationPlanes[] = {allContinuation[0].data(), allContinuation[1].data()};
	double* skippedContinuationPlanes[] = {nullptr, keptContinuation.data()};
	allOutputs.process(continuationPlanes, static_cast<uint32_t>(continuation.size()), allContinuationPlanes);
	skippedOutput.process(continuationPlanes, static_cast<uint32_t>(continuation.size()), skippedContinuationPlanes);
	harness.expect(sameBits(keptContinuation, allContinuation[1]),
		"history advances while another output plane is null");
}

TEST_CASE(RateConverterTests, testOversizedBlockIsRefusedWhole)
{
	constexpr uint32_t frames = 256;
	RateConverter refused;
	RateConverter twin;
	refused.prepare(1, 44100.0, 48000.0, frames);
	twin.prepare(1, 44100.0, 48000.0, frames);

	const std::vector<double> tooLong(frames + 1, 0.5);
	const double* tooLongPlanes[] = {tooLong.data()};
	std::vector<double> untouched(refused.maxOutputFrames() + 8, 9.0);
	double* untouchedPlanes[] = {untouched.data()};
	harness.expectEqual(refused.process(tooLongPlanes, frames + 1, untouchedPlanes), 0u,
		"a block longer than maxInputFrames returns zero frames");
	harness.expect(std::all_of(untouched.begin(), untouched.end(), [](double sample) {
		return sample == 9.0;
	}), "a refused block writes nothing");

	std::vector<double> input(frames);
	for (uint32_t frame = 0; frame < frames; frame++)
		input[frame] = std::sin(0.05 * frame);
	const double* inputPlanes[] = {input.data()};
	std::vector<double> refusedOutput(refused.outputFramesFor(frames));
	std::vector<double> twinOutput(twin.outputFramesFor(frames));
	double* refusedPlanes[] = {refusedOutput.data()};
	double* twinPlanes[] = {twinOutput.data()};
	refused.process(inputPlanes, frames, refusedPlanes);
	twin.process(inputPlanes, frames, twinPlanes);
	harness.expect(sameBits(refusedOutput, twinOutput),
		"a refused block leaves the history and phase as they were");
}
