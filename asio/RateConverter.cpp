/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/RateConverter.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>

#include "hwy/highway.h"

namespace hn = hwy::HWY_NAMESPACE;

namespace eapo::asio
{
	namespace
	{
		constexpr double pi = 3.1415926535897932384626433832795;

		bool reducedRatio(double inputRate, double outputRate, uint32_t& up, uint32_t& down) noexcept
		{
			if (!std::isfinite(inputRate) || !std::isfinite(outputRate)
				|| inputRate <= 0.0 || outputRate <= 0.0
				|| std::floor(inputRate) != inputRate || std::floor(outputRate) != outputRate
				|| inputRate == outputRate)
			{
				return false;
			}

			// ASIO rates are whole hertz but arrive as doubles. Reducing with fmod
			// keeps large exactly represented rates out of an intermediate integer.
			double left = inputRate;
			double right = outputRate;
			while (right != 0.0)
			{
				const double remainder = std::fmod(left, right);
				left = right;
				right = remainder;
			}
			const double upValue = outputRate / left;
			const double downValue = inputRate / left;
			if (upValue > static_cast<double>(RateConverter::maxPhases)
				|| downValue > static_cast<double>((std::numeric_limits<uint32_t>::max)())
				|| std::floor(upValue) != upValue || std::floor(downValue) != downValue)
			{
				return false;
			}
			up = static_cast<uint32_t>(upValue);
			down = static_cast<uint32_t>(downValue);
			return up != 0 && down != 0;
		}

		double besselI0(double value) noexcept
		{
			const double factor = value * value * 0.25;
			double term = 1.0;
			double sum = 1.0;
			for (uint32_t order = 1;; order++)
			{
				const double divisor = static_cast<double>(order) * static_cast<double>(order);
				term *= factor / divisor;
				sum += term;
				if (term < 1.0e-21 * sum)
					return sum;
			}
		}

		double fixedDotSum(const double* const values, uint32_t count) noexcept
		{
			double sums[4] = {};
			for (uint32_t index = 0; index < count; index++)
				sums[index & 3u] += values[index];
			return (sums[0] + sums[1]) + (sums[2] + sums[3]);
		}

		// Four fixed partial sums, two to a vector, whatever vector width the
		// build targets. Their fixed reduction order makes every output bit
		// identical regardless of how the input is divided into blocks, and
		// matches fixedDotSum.
		double fixedDot(std::span<const double> coefficients, std::span<const double> history) noexcept
		{
			const hn::Full128<double> d;
			const size_t count = (std::min)(coefficients.size(), history.size());
			auto low = hn::Zero(d);
			auto high = hn::Zero(d);
			size_t index = 0;
			for (; count - index >= 4; index += 4)
			{
				low = hn::Add(low, hn::Mul(hn::LoadU(d, coefficients.data() + index), hn::LoadU(d, history.data() + index)));
				high = hn::Add(high, hn::Mul(hn::LoadU(d, coefficients.data() + index + 2), hn::LoadU(d, history.data() + index + 2)));
			}
			double sums[4];
			hn::StoreU(low, d, sums);
			hn::StoreU(high, d, sums + 2);
			for (; index < count; index++)
				sums[index & 3u] += coefficients[index] * history[index];
			return (sums[0] + sums[1]) + (sums[2] + sums[3]);
		}
	}

	bool RateConverter::supports(double inputRate, double outputRate) noexcept
	{
		uint32_t up = 0;
		uint32_t down = 0;
		return reducedRatio(inputRate, outputRate, up, down);
	}

	void RateConverter::prepare(uint32_t channels, double inputRate, double outputRate, uint32_t maxInputFrames)
	{
		uint32_t localUp = 0;
		uint32_t localDown = 0;
		if (channels == 0 || maxInputFrames == 0
			|| !reducedRatio(inputRate, outputRate, localUp, localDown))
		{
			throw std::invalid_argument("unsupported fixed sample-rate conversion");
		}

		const double lowRate = (std::min)(inputRate, outputRate);
		const double passband = passbandEnd * lowRate * 0.5;
		const double stopband = lowRate * 0.5;
		const double prototypeRate = static_cast<double>(localUp) * inputRate;
		const double transitionWidth = 2.0 * pi * (stopband - passband) / prototypeRate;
		const double estimatedLength = std::ceil((stopbandDb - 7.95) / (2.285 * transitionWidth)) + 1.0;
		if (!std::isfinite(estimatedLength)
			|| estimatedLength > static_cast<double>((std::numeric_limits<uint64_t>::max)()))
		{
			throw std::length_error("rate-converter kernel is too long");
		}
		const uint64_t totalEstimate = static_cast<uint64_t>(estimatedLength);
		const uint64_t localTaps64 = (totalEstimate + localUp - 1u) / localUp;
		if (localTaps64 == 0 || localTaps64 > (std::numeric_limits<uint32_t>::max)())
			throw std::length_error("rate-converter phase is too long");
		const uint32_t localTaps = static_cast<uint32_t>(localTaps64);
		const uint64_t prototypeLength64 = localTaps64 * localUp;
		if (prototypeLength64 > (std::numeric_limits<size_t>::max)() / sizeof(double))
			throw std::length_error("rate-converter coefficients do not fit in memory");
		const size_t prototypeLength = static_cast<size_t>(prototypeLength64);

		const uint64_t outputProduct = static_cast<uint64_t>(maxInputFrames) * localUp;
		const uint64_t localMaxOutput64 = (outputProduct + localDown - 1u) / localDown;
		if (localMaxOutput64 > (std::numeric_limits<uint32_t>::max)())
			throw std::length_error("rate-converter output count does not fit in uint32_t");
		const uint32_t localMaxOutput = static_cast<uint32_t>(localMaxOutput64);

		const uint64_t historyStride64 = localTaps64 - 1u + maxInputFrames;
		if (historyStride64 > (std::numeric_limits<size_t>::max)()
			|| historyStride64 > (std::numeric_limits<uint64_t>::max)() / channels)
		{
			throw std::length_error("rate-converter history does not fit in memory");
		}
		const uint64_t historyCount64 = historyStride64 * channels;
		if (historyCount64 > (std::numeric_limits<size_t>::max)() / sizeof(double))
			throw std::length_error("rate-converter history does not fit in memory");

		std::vector<double> localCoefficients(prototypeLength);
		std::vector<double> localHistory(static_cast<size_t>(historyCount64), 0.0);
		const double beta = 0.1102 * (stopbandDb - 8.7);
		const double windowScale = 1.0 / besselI0(beta);
		const double centre = (static_cast<double>(prototypeLength64) - 1.0) * 0.5;
		const double cutoff = (passband + stopband) * 0.5;
		const double angularCutoff = 2.0 * pi * cutoff / prototypeRate;

		for (uint32_t phase = 0; phase < localUp; phase++)
		{
			const auto row = std::span(localCoefficients).subspan(static_cast<size_t>(phase) * localTaps, localTaps);
			for (uint32_t tap = 0; tap < localTaps; tap++)
			{
				const uint64_t point = phase + static_cast<uint64_t>(tap) * localUp;
				const double distance = static_cast<double>(point) - centre;
				const double radius = distance / centre;
				const double windowRoot = std::sqrt((std::max)(0.0, 1.0 - radius * radius));
				const double window = besselI0(beta * windowRoot) * windowScale;
				const double ideal = distance == 0.0
					? angularCutoff / pi : std::sin(angularCutoff * distance) / (pi * distance);
				row[localTaps - 1u - tap] = ideal * window;
			}

			double phaseSum = fixedDotSum(row.data(), localTaps);
			for (uint32_t tap = 0; tap < localTaps; tap++)
				row[tap] /= phaseSum;
			// Match the process() reduction order as well as its mathematical sum.
			// The correction normally reaches exactly one on the first iteration.
			for (uint32_t correction = 0; correction < 4; correction++)
			{
				phaseSum = fixedDotSum(row.data(), localTaps);
				if (phaseSum == 1.0)
					break;
				row[localTaps / 2u] += 1.0 - phaseSum;
			}
		}

		coefficients_.swap(localCoefficients);
		history_.swap(localHistory);
		channels_ = channels;
		maxInputFrames_ = maxInputFrames;
		maxOutputFrames_ = localMaxOutput;
		up_ = localUp;
		down_ = localDown;
		taps_ = localTaps;
		inputRate_ = inputRate;
		outputRate_ = outputRate;
		delayInputFrames_ = (static_cast<double>(prototypeLength64) - 1.0)
			/ (2.0 * static_cast<double>(localUp));
		position_ = 0;
	}

	void RateConverter::reset() noexcept
	{
		std::fill(history_.begin(), history_.end(), 0.0);
		position_ = 0;
	}

	uint32_t RateConverter::outputFramesFor(uint32_t inputFrames) const noexcept
	{
		if (up_ == 0 || down_ == 0)
			return 0;
		const uint64_t blockEnd = static_cast<uint64_t>(inputFrames) * up_;
		if (blockEnd <= position_)
			return 0;
		const uint64_t distance = blockEnd - position_;
		return static_cast<uint32_t>((distance + down_ - 1u) / down_);
	}

	uint32_t RateConverter::process(const double* const* input, uint32_t inputFrames,
		double* const* output) noexcept
	{
		// A block longer than prepare() allowed would run past the history
		// buffer; it is refused whole rather than cut.
		if (inputFrames == 0 || up_ == 0 || inputFrames > maxInputFrames_)
			return 0;

		const uint32_t outputFrames = outputFramesFor(inputFrames);
		const size_t carried = taps_ - 1u;
		const size_t stride = carried + maxInputFrames_;
		// In range below: outputFramesFor() stops at the last frame whose phase
		// and taps lie inside what prepare() sized for this block.
		const std::span<const double> coefficients(coefficients_);
		const std::span<const double> history(history_);
		for (uint32_t channel = 0; channel < channels_; channel++)
		{
			const size_t historyOffset = static_cast<size_t>(channel) * stride;
			const double* const inputPlane = input != nullptr ? input[channel] : nullptr;
			if (inputPlane != nullptr)
				std::memcpy(&history_[historyOffset + carried], inputPlane, sizeof(double) * inputFrames);
			else
				std::fill_n(history_.begin() + historyOffset + carried, inputFrames, 0.0);

			double* const outputPlane = output != nullptr ? output[channel] : nullptr;
			if (outputPlane != nullptr)
			{
				for (uint32_t frame = 0; frame < outputFrames; frame++)
				{
					const uint64_t framePosition = position_ + static_cast<uint64_t>(frame) * down_;
					const size_t inputFrame = static_cast<size_t>(framePosition / up_);
					const uint32_t phase = static_cast<uint32_t>(framePosition % up_);
					outputPlane[frame] = fixedDot(coefficients.subspan(static_cast<size_t>(phase) * taps_, taps_),
						history.subspan(historyOffset + inputFrame, taps_));
				}
			}

			std::memmove(&history_[historyOffset], &history_[historyOffset + inputFrames], sizeof(double) * carried);
		}
		position_ += static_cast<uint64_t>(outputFrames) * down_
			- static_cast<uint64_t>(inputFrames) * up_;
		return outputFrames;
	}
}
