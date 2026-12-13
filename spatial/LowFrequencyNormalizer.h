/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <span>
#include <vector>

namespace eapo::spatial
{
	class LowFrequencyNormalizer
	{
	public:
		static constexpr unsigned taps = 257;
		static constexpr unsigned delayFrames = 128;

		// Strength is clamped to [0, 1]. Zero bypasses both correction and delay.
		LowFrequencyNormalizer(unsigned channels, double strength, double sampleRate, unsigned maxFrames);
		bool enabled() const noexcept;
		unsigned latencyFrames() const noexcept;
		struct Fit
		{
			double a1 = 0.0;
			double a2 = 0.0;
		};
		Fit fit(std::span<const double> gains) const noexcept;
		// In place on one channel. Null correction inputs mean silence. Blocks
		// longer than maxFrames leave the signal and all histories untouched.
		void process(unsigned channel, double* mainSignal, const double* m1, const double* m2, unsigned frames) noexcept;
		void reset() noexcept;

	private:
		struct Correction
		{
			std::array<double, taps - 1> history{};
			unsigned live = 0;
		};
		struct Channel
		{
			std::array<double, delayFrames> delay{};
			Correction first;
			Correction second;
		};

		using Kernel = std::array<double, taps>;
		void correct(Correction& state, const Kernel& kernel, double* mainSignal,
			const double* mix, unsigned frames) noexcept;
		double qMin_;
		unsigned maxFrames_;
		Kernel h1_{};
		Kernel h2_{};
		std::vector<Channel> channels_;
		std::vector<double> scratch_;
	};
}
