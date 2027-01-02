/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"

#include "spatial/LowFrequencyNormalizer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace eapo::spatial
{
	namespace
	{
		// Laitinen et al. (2014): frequency-dependent p-norm for VBAP.
		double pValue(double frequency, double rootStrength) noexcept
		{
			const double m = (std::max)(0.0, 1.0 - 8.5e-5 * frequency);
			const double p0 = 1.5 - 0.5 * std::cos(4.7 * std::tanh(4.5e-4 * frequency)) * m;
			return (p0 - 2.0) * rootStrength + 2.0;
		}

		double phi(std::span<const double> gains, double p) noexcept
		{
			double sum2 = 0.0;
			double sumP = 0.0;
			for (double gain : gains)
			{
				if (gain > 0.0)
				{
					sum2 += gain * gain;
					sumP += std::pow(gain, p);
				}
			}
			if (sum2 <= 0.0 || sumP <= 0.0)
				return 1.0;
			return std::sqrt(sum2) / std::pow(sumP, 1.0 / p);
		}
	}

	LowFrequencyNormalizer::LowFrequencyNormalizer(unsigned channels, double strength, double sampleRate, unsigned maxFrames)
		: qMin_(-std::sqrt(std::clamp(strength, 0.0, 1.0))), maxFrames_(maxFrames)
	{
		if (!enabled())
			return;
		channels_.resize(channels);
		scratch_.resize(size_t(maxFrames) + taps - 1);

		// Inverse cosine sums for q(f) = p(f) - 2 and q(f)^2. Sample the
		// frequency grid once; both FIRs and every tap use the same values.
		constexpr unsigned grid = 8192;
		std::vector<double> q(grid / 2 + 1);
		for (unsigned k = 0; k <= grid / 2; ++k)
			q[k] = pValue(sampleRate * k / grid, -qMin_) - 2.0;

		constexpr unsigned centre = taps - 1;
		constexpr unsigned designTaps = 2 * centre + 1;
		std::array<double, designTaps> window{}, h1{}, h2{};
		double windowSum = 0.0;
		double sum1 = 0.0;
		double sum2 = 0.0;
		for (unsigned t = 0; t < designTaps; ++t)
		{
			const double n = static_cast<double>(t) - centre;
			double s1 = 0.0;
			double s2 = 0.0;
			for (unsigned k = 0; k <= grid / 2; ++k)
			{
				const double weight = k == 0 || k == grid / 2 ? 1.0 : 2.0;
				const double cosine = std::cos(2.0 * std::numbers::pi * k * n / grid);
				s1 += weight * q[k] * cosine;
				s2 += weight * q[k] * q[k] * cosine;
			}
			window[t] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * (t + 1) / (designTaps + 1));
			h1[t] = s1 / grid * window[t];
			h2[t] = s2 / grid * window[t];
			windowSum += window[t];
			sum1 += h1[t];
			sum2 += h2[t];
		}
		// Restore the DC response lost to windowing.
		for (unsigned t = 0; t < designTaps; ++t)
		{
			h1[t] += (q[0] - sum1) * window[t] / windowSum;
			h2[t] += (q[0] * q[0] - sum2) * window[t] / windowSum;
		}
		// Fold each symmetric pair onto its causal tap, preserving the real response.
		h1_[0] = h1[centre];
		h2_[0] = h2[centre];
		for (unsigned t = 1; t < taps; ++t)
		{
			h1_[t] = 2.0 * h1[centre + t];
			h2_[t] = 2.0 * h2[centre + t];
		}
	}

	bool LowFrequencyNormalizer::enabled() const noexcept
	{
		return qMin_ < 0.0;
	}

	unsigned LowFrequencyNormalizer::latencyFrames() const noexcept
	{
		return 0;
	}

	LowFrequencyNormalizer::Fit LowFrequencyNormalizer::fit(std::span<const double> gains) const noexcept
	{
		if (!enabled() || std::count_if(gains.begin(), gains.end(), [](double g) noexcept { return g > 0.0; }) < 2)
			return {};
		// Fit phi as 1 + a1*q + a2*q^2 at the midpoint and DC.
		const double q1 = 0.5 * qMin_;
		const double d1 = phi(gains, 2.0 + q1) - 1.0;
		const double d2 = phi(gains, 2.0 + qMin_) - 1.0;
		const double a2 = (d2 - 2.0 * d1) / (2.0 * q1 * q1);
		return {(d1 - a2 * q1 * q1) / q1, a2};
	}

	void LowFrequencyNormalizer::process(unsigned channel, double* mainSignal, const double* m1,
		const double* m2, unsigned frames) noexcept
	{
		if (!enabled() || frames > maxFrames_ || !frames || channel >= channels_.size() || !mainSignal)
			return;
		Channel& state = channels_[channel];
		correct(state.first, h1_, mainSignal, m1, frames);
		correct(state.second, h2_, mainSignal, m2, frames);
	}

	void LowFrequencyNormalizer::correct(Correction& state, const Kernel& kernel, double* mainSignal,
		const double* mix, unsigned frames) noexcept
	{
		const bool quiet = !mix || std::all_of(mix, mix + frames, [](double value) noexcept { return value == 0.0; });
		if (quiet && !state.live)
			return;

		// Scratch = [history | input]. Accumulate one tap at a time so the frame
		// loop can vectorize, including when the block is shorter than a tap tail.
		std::copy_n(state.history.begin(), taps - 1, scratch_.begin());
		if (mix)
			std::copy_n(mix, frames, scratch_.begin() + (taps - 1));
		else
			std::fill_n(scratch_.begin() + (taps - 1), frames, 0.0);
		for (size_t t = 0; t < taps; ++t)
		{
			const double coefficient = kernel[taps - 1 - t];
			const auto input = std::span(scratch_).subspan(t, frames);
			for (unsigned i = 0; i < frames; ++i)
				mainSignal[i] += coefficient * input[i];
		}
		std::copy_n(scratch_.begin() + frames, taps - 1, state.history.begin());
		state.live = quiet ? state.live - (std::min)(state.live, frames) : taps - 1;
	}

	void LowFrequencyNormalizer::reset() noexcept
	{
		std::fill(channels_.begin(), channels_.end(), Channel{});
	}
}
