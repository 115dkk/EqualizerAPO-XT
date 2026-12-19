/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <vector>

namespace eapo::asio::wasapi
{
	// One schedule for all channels. Leave the last historyFrames samples
	// in the queue, so the next block needs no copy of the filter state.
	struct DriftStep
	{
		double phase = 0.0;
		double ratio = 1.0;
		unsigned consumed(unsigned frames) const noexcept {return static_cast<unsigned>(phase + frames * ratio);}
		double nextPhase(unsigned frames) const noexcept {return phase + frames * ratio - consumed(frames);}
	};

	class DriftResampler
	{
	public:
		static constexpr unsigned taps = 64;
		static constexpr unsigned historyFrames = taps - 1;
		static constexpr unsigned delayFrames = taps / 2;
		void prepare();
		// input starts historyFrames before the cursor and includes the
		// sample at floor(phase + (frames - 1) * ratio). One plane per call.
		void process(const double* input, double* output, unsigned frames, const DriftStep& step) const noexcept;
		static unsigned required(unsigned frames, const DriftStep& step) noexcept;

	private:
		static constexpr unsigned phases = 512;
		std::vector<double> kernel_;
	};
}
