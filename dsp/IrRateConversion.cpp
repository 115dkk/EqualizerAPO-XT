/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

#include "dsp/FftwPlanningPolicy.h"
#include "dsp/FftwRAII.h"
#include "dsp/IrRateConversion.h"
#include "dsp/KaiserWindow.h"
#include "runtime/concurrency/ParallelExecutor.h"

namespace
{
	using Channel = std::vector<double>;
	using Channels = std::vector<Channel>;
	constexpr double pi = std::numbers::pi;

	struct Ratio
	{
		unsigned up;
		unsigned down;
	};

	Ratio rateRatio(double source, double target) noexcept
	{
		if (!std::isfinite(source) || !std::isfinite(target) || source <= 0 || target <= 0
			|| std::floor(source) != source || std::floor(target) != target || std::abs(source - target) <= 1
			|| source > UINT32_MAX || target > UINT32_MAX)
			return {};
		const unsigned in = static_cast<unsigned>(source);
		const unsigned out = static_cast<unsigned>(target);
		const unsigned divisor = std::gcd(in, out);
		// The longer term sets the kernel length, including for downsampling.
		if ((std::max)(in, out) / divisor > 4096)
			return {};
		return {out / divisor, in / divisor};
	}

	// Prototype indices use signed 64-bit arithmetic: m starts before zero,
	// and the last sample is at most UINT32_MAX * 4096 plus the kernel span.
	struct Kernel
	{
		explicit Kernel(Ratio ratio) : up(ratio.up), down(ratio.down)
		{
			// Express both edges as fractions of the prototype rate.
			const double stop = 0.5 / (std::max)(up, down);
			const double pass = (20000.0 / 22050.0) * stop;
			const double width = 2 * pi * (stop - pass);
			const double length = std::ceil((150.0 - 7.95) / (2.285 * width)) + 1;
			if (length > UINT32_MAX)
				throw std::length_error("IR conversion kernel is too long");
			centre = static_cast<int64_t>(length) / 2;
			padding = static_cast<unsigned>((centre + down - 1) / down);
			const int64_t taps = 2 * centre + 1;
			stride = (taps + up - 1) / up;
			if (static_cast<uint64_t>(stride * up) > coefficients.max_size())
				throw std::length_error("IR conversion coefficients do not fit in memory");
			coefficients.resize(static_cast<size_t>(stride * up));
			constexpr double beta = 0.1102 * (150.0 - 8.7);
			const double scale = 1 / besselI0(beta);
			const double cutoff = pi * (pass + stop);
			double sum = 0;
			for (int64_t k = 0; k < taps; ++k)
			{
				const double d = static_cast<double>(k - centre);
				const double radius = d / centre;
				const double window = scale * besselI0(beta * std::sqrt(1 - radius * radius));
				const double sinc = d == 0 ? cutoff / pi : std::sin(cutoff * d) / (pi * d);
				coefficients[static_cast<size_t>((k % up) * stride + k / up)] = sinc * window;
				sum += sinc * window;
			}
			// An IR preserves DC gain, so the interpolation gain also includes fin/fout.
			const double gain = down / sum;
			for (double& value : coefficients)
				value *= gain;
		}

		double sample(const Channel& x, unsigned frames, int64_t m) const
		{
			const int64_t index = centre + m * down;
			if (index < 0)
				return 0;
			const int64_t last = index / up;
			const int64_t phase = index % up;
			const int64_t row = phase * stride;
			const int64_t begin = (std::max)(int64_t{0}, last + 1 - frames);
			const int64_t end = (std::min)(last + 1, stride);
			double sum = 0;
			for (int64_t tap = begin; tap < end; ++tap)
				sum += x[static_cast<size_t>(last - tap)] * coefficients[static_cast<size_t>(row + tap)];
			return sum;
		}

		int64_t up, down, centre, stride;
		unsigned padding;
		Channel coefficients;
	};

	int fftLength(uint64_t minimum)
	{
		// The FFT length must fit an int and both allocation byte counts
		// must fit size_t, including the extra complex Nyquist bin.
		const uint64_t length = std::bit_ceil(minimum);
		if (length > INT32_MAX || length + 2 > SIZE_MAX / sizeof(double))
			throw std::length_error("IR conversion FFT is too long");
		return static_cast<int>(length);
	}

	// Reuse the same buffers and plans for every channel, including when
	// the source spectrum needs a much longer FFT than the reconstruction.
	struct Transform
	{
		explicit Transform(int length, bool inverse = true)
			: size(length), time(fftw::allocateReal(length)), bins(fftw::allocateComplex(length / 2 + 1))
		{
			FftwPlanningPolicy::Session planning;
			forward = fftw::makeRealToComplexPlan(size, time.get(), bins.get());
			if (inverse)
				backward = fftw::makeComplexToRealPlan(size, bins.get(), time.get());
		}

		void magnitude(const Channel& x, unsigned frames)
		{
			std::fill_n(time.get(), size, 0.0);
			// Folding modulo the capped source FFT size evaluates every input
			// sample at those bins even when the file exceeds the cap.
			for (unsigned i = 0; i < frames; ++i)
				time.get()[i & (size - 1)] += x[i];
			fftw_execute(forward.get());
			for (int k = 0; k <= size / 2; ++k)
			{
				auto& bin = bins.get()[k];
				bin[0] = std::hypot(bin[0], bin[1]);
			}
		}

		void minimumPhase()
		{
			auto* spectrum = bins.get();
			double* data = time.get();
			double peak = 0;
			for (int k = 0; k <= size / 2; ++k)
				peak = (std::max)(peak, spectrum[k][0]);
			if (peak == 0)
			{
				std::fill_n(data, size, 0.0);
				return;
			}
			for (int k = 0; k <= size / 2; ++k)
			{
				spectrum[k][0] = std::log((std::max)(peak * 1e-12, spectrum[k][0]));
				spectrum[k][1] = 0;
			}
			fftw_execute(backward.get());
			// Fold the real cepstrum, counting DC and Nyquist only once.
			data[0] /= size;
			for (int i = 1; i < size / 2; ++i)
				data[i] *= 2.0 / size;
			data[size / 2] /= size;
			for (int i = size / 2 + 1; i < size; ++i)
				data[i] = 0.0;
			fftw_execute(forward.get());
			for (int k = 0; k <= size / 2; ++k)
			{
				const double gain = std::exp(spectrum[k][0]) / size;
				const double angle = spectrum[k][1];
				spectrum[k][0] = gain * std::cos(angle);
				spectrum[k][1] = gain * std::sin(angle);
			}
			fftw_execute(backward.get());
		}

		int size;
		fftw::RealBuffer time;
		fftw::ComplexBuffer bins;
		fftw::Plan forward, backward;
	};

	IrConversionVerdict classify(const Channels& channels, unsigned frames, const Kernel& kernel)
	{
		std::vector<double> energy;
		energy.reserve(channels.size());
		bool quiet = true;
		for (const auto& x : channels)
		{
			if (x.size() < frames)
				throw std::length_error("IR channel is shorter than declared");
			energy.push_back(std::inner_product(x.begin(), x.begin() + frames, x.begin(), 0.0));
			if (!quiet || energy.back() == 0)
				continue;
			double before = 0;
			for (unsigned i = 1; i <= kernel.padding; ++i)
			{
				const double value = kernel.sample(x, frames, -static_cast<int64_t>(i));
				before += value * value;
			}
			// Estimate total output energy as source energy times fin/fout.
			quiet = before <= 1e-8 * energy.back() * kernel.down / kernel.up;
		}
		if (quiet)
			return {IrConversionKind::Centred, 0};

		Transform source(fftLength(uint64_t{8} * frames));
		for (size_t c = 0; c < channels.size(); ++c)
		{
			if (energy[c] == 0)
				continue;
			const auto& x = channels[c];
			source.magnitude(x, frames);
			source.minimumPhase();
			double error = 0;
			for (unsigned i = 0; i < frames; ++i)
			{
				const double delta = x[i] - source.time.get()[i];
				error += delta * delta;
			}
			if (error > 1e-6 * energy[c])
				return {IrConversionKind::Padded, kernel.padding};
		}
		return {IrConversionKind::MinimumPhase, 0};
	}

	void convertMinimumPhase(const Channels& channels, unsigned frames, Ratio ratio, IrConversionResult& result)
	{
		Transform source(fftLength((std::min)(uint64_t{64} * frames, uint64_t{1} << 24)), false);
		Transform output(fftLength(uint64_t{16} * (std::max)(frames, result.frames)));
		const double step = static_cast<double>(source.size) * ratio.up / output.size / ratio.down;
		for (size_t c = 0; c < channels.size(); ++c)
		{
			source.magnitude(channels[c], frames);
			for (int k = 0; k <= output.size / 2; ++k)
			{
				const double position = (std::min)(k * step, source.size * 0.5);
				const int left = static_cast<int>(position);
				const int right = (std::min)(left + 1, source.size / 2);
				output.bins.get()[k][0] = std::lerp(source.bins.get()[left][0], source.bins.get()[right][0], position - left);
			}
			output.minimumPhase();
			result.channels[c].assign(output.time.get(), output.time.get() + result.frames);
		}
	}
}

bool irRateConversionSupported(double sourceRate, double targetRate) noexcept
{
	return rateRatio(sourceRate, targetRate).up != 0;
}

IrConversionVerdict classifyIrRateConversion(const Channels& channels, unsigned frames,
	double sourceRate, double targetRate)
{
	const Ratio ratio = rateRatio(sourceRate, targetRate);
	if (!ratio.up || !frames || channels.empty())
		return {};
	return classify(channels, frames, Kernel(ratio));
}

IrConversionResult convertIrRate(const Channels& channels, unsigned frames,
	double sourceRate, double targetRate, unsigned maxFrames)
{
	const Ratio ratio = rateRatio(sourceRate, targetRate);
	if (!ratio.up || !frames || channels.empty())
		return {};
	// Only classification can tell whether the kernel tail and padding are needed.
	const int64_t duration = (int64_t{frames} * ratio.up + ratio.down - 1) / ratio.down;
	if (duration > maxFrames)
		throw IrConversionTooLong(static_cast<uint64_t>(duration));
	const Kernel kernel(ratio);
	IrConversionResult result;
	result.verdict = classify(channels, frames, kernel);
	const int64_t delay = result.verdict.addedDelayFrames;
	const bool minimumPhase = result.verdict.kind == IrConversionKind::MinimumPhase;
	const int64_t length = minimumPhase ? duration
		: ((frames - 1) * kernel.up + kernel.centre) / kernel.down + 1 + delay;
	if (length > maxFrames)
		throw IrConversionTooLong(static_cast<uint64_t>(length));
	result.frames = static_cast<unsigned>(length);
	result.channels.resize(channels.size());
	if (minimumPhase)
		convertMinimumPhase(channels, frames, ratio, result);
	else
	{
		ParallelExecutor::forEach(channels.size(), [&](size_t c) {
			auto& y = result.channels[c];
			y.resize(result.frames);
			for (unsigned i = 0; i < result.frames; ++i)
				y[i] = kernel.sample(channels[c], frames, i - delay);
		});
	}
	return result;
}
