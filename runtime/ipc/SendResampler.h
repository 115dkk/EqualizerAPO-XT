// MIT License
//
// Portions copyright (c) 2026 weirdsoup (Custom Audio Manager, https://github.com/weirdsoup), MIT License
// Copyright (c) 2026 115dkk
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

#include <cstdint>
#include <vector>

namespace eapo::ipc::send
{
	// Fractional source-rate conversion for a Send receiver. prepare() performs
	// every allocation and builds the polyphase sinc table. push() and render()
	// are realtime-safe and use no locks, allocation, clocks, or trigonometry.
	class SendResampler
	{
	public:
		static constexpr double maximumCorrectionPpm = 1000.0;
		static constexpr double maximumSlewPpmPerSecond = 200.0;
		// The controller's proportional gain: ppm of correction per second by
		// which the output plays later (or earlier) than its target.
		static constexpr double proportionalPpmPerSecond = 0.3e6;
		static constexpr uint32_t phaseCount = 1024;

		enum class RenderStatus
		{
			Delivered,
			Priming,
			Underrun
		};

		struct Stats
		{
			double correctionPpm = 0.0;
			uint32_t bufferedFrames = 0;
			uint64_t consumedFrames = 0;
			uint64_t underruns = 0;
			uint64_t overruns = 0;
			bool primed = false;
		};

		// The causal kernel has twice this many taps. At equal rates and while
		// upsampling it is 48 source frames; downsampling scales it by the nominal
		// source/destination ratio so the 6 percent transition band remains useful.
		static uint32_t filterDelayFrames(double sourceRate, double destinationRate);

		// How far the output may run ahead of its target, in source frames, while
		// the controller catches up with a consumer whose clock is faster than the
		// producer's: the error at which the proportional term alone asks for the
		// maximum correction (3.3 ms). A reader that keeps this much queued beyond
		// what one block takes does not run dry while the controller settles.
		// Measured on the reader: 0.5 ms at 200 ppm, 1.3 ms at 500 ppm, 2.7 ms at
		// 1000 ppm.
		static uint32_t settlingHeadroomFrames(double sourceRate);

		void prepare(uint32_t channels, double sourceRate, double destinationRate,
			uint32_t capacityFrames, uint32_t targetFrames);
		void reset() noexcept;
		void setDriftCorrection(bool enabled) noexcept {driftCorrectionEnabled_ = enabled;}

		uint32_t push(const float* const* channels, uint32_t frameCount) noexcept;
		// Null planes discard their channel while time advances. When add is false,
		// every non-null destination is cleared before rendering; when true, rendered
		// samples are added and silence leaves the destination unchanged.
		//
		// arrivalLead is how many source frames the producer has made since the
		// last frame that was pushed, at the moment this block starts playing: a
		// sender that writes a block every 10 ms and wrote 4 ms ago is 4 ms of
		// frames ahead of the queue. The controller holds
		//   queued frames + arrivalLead (+ what arrives while the block plays)
		// at the target, which is how far the output plays behind the producer
		// (less the kernel delay), and not the queue length itself: the queue
		// is filled a block at a time, so its length depends on when it is read.
		// A caller that pushes just before it renders passes 0.
		RenderStatus render(double* const* channels, uint32_t frameCount, bool add,
			double arrivalLead = 0.0) noexcept;

		// Drops the oldest queued frames so that at most keepFrames stay queued, and
		// starts the reader afresh as an underrun does: history, phase and the
		// controller are cleared and the reader primes again, at once if what
		// stays queued reaches the target. For a caller whose queue holds more
		// than rate correction should drain; nothing in this class calls it.
		// Returns how many frames were dropped. Realtime-safe.
		uint32_t restartWithNewest(uint32_t keepFrames) noexcept;

		Stats stats() const noexcept;

	private:
		void clearConsumerState() noexcept;
		void discardQueued() noexcept;
		void updateCorrection(double occupancyFrames) noexcept;

		uint32_t channels_ = 0;
		uint32_t capacityFrames_ = 0;
		uint32_t targetFrames_ = 0;
		uint32_t tapCount_ = 0;
		double nominalStep_ = 1.0;
		double inverseSourceRate_ = 0.0;
		double outputPeriod_ = 0.0;
		double occupancyFilterAlpha_ = 0.0;
		double slewPerOutputFrame_ = 0.0;

		std::vector<double> ring_;
		std::vector<double> history_;
		std::vector<double> coefficients_;
		std::vector<double> weights_;
		std::vector<uint32_t> nonzeroHistory_;

		uint64_t producerWrite_ = 0;
		uint64_t consumerRead_ = 0;
		uint32_t producerFrame_ = 0;
		uint32_t consumerFrame_ = 0;
		uint32_t historyNext_ = 0;
		double sourcePhase_ = 1.0;
		double filteredOccupancy_ = 0.0;
		double integralPpm_ = 0.0;
		double correctionPpm_ = 0.0;
		double lastWeightFraction_ = -1.0;
		uint64_t underruns_ = 0;
		uint64_t overruns_ = 0;
		bool primed_ = false;
		bool overflowPending_ = false;
		bool driftCorrectionEnabled_ = true;
	};
}
