/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/DriftResampler.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace eapo::asio::wasapi
{
	void DriftResampler::prepare()
	{
		if (!kernel_.empty())
			return;
		kernel_.resize((phases + 1) * taps);
		for (unsigned p = 0; p <= phases; p++)
		{
			const auto row = std::span(kernel_).subspan(p * taps, taps);
			const double center = historyFrames - delayFrames + static_cast<double>(p) / phases;
			double sum = 0.0;
			for (unsigned i = 0; i < taps; i++)
			{
				// Four-term Blackman-Harris centered on the fractional sample.
				const double x = std::numbers::pi * (i - center);
				const double angle = x / delayFrames;
				const double window = 0.35875 + 0.48829 * std::cos(angle) + 0.14128 * std::cos(2 * angle) + 0.01168 * std::cos(3 * angle);
				row[i] = x == 0.0 ? 1.0 : std::sin(x) * window / x;
				sum += row[i];
			}
			for (unsigned i = 0; i < taps; i++)
				row[i] /= sum;
		}
	}

	unsigned DriftResampler::required(unsigned frames, const DriftStep& step) noexcept
	{
		return frames == 0 ? 0 : historyFrames + std::max(step.consumed(frames), step.consumed(frames - 1) + 1);
	}

	void DriftResampler::process(const double* input, double* output, unsigned frames, const DriftStep& step) const noexcept
	{
		for (unsigned f = 0; f < frames; f++)
		{
			const double position = step.phase + f * step.ratio;
			const unsigned offset = static_cast<unsigned>(position);
			const double phase = (position - offset) * phases;
			const unsigned index = static_cast<unsigned>(phase);
			const size_t row = index * taps;
			double a = 0.0, b = 0.0;
			for (unsigned i = 0; i < taps; i++)
			{
				a += input[offset + i] * kernel_[row + i];
				b += input[offset + i] * kernel_[row + taps + i];
			}
			output[f] = a + (phase - index) * (b - a);
		}
	}
}
