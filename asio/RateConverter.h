/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Fixed-ratio sample-rate conversion for the ASIO wrapper: the application
	plays at one rate, the device runs at another, and both follow the same
	clock (the device's buffer switch drives the application's), so the ratio
	is an exact fraction and nothing has to track drift.

	The converter is a polyphase FIR. With the ratio reduced to L/M (output
	rate = input rate * L / M), it holds L sets of coefficients cut from one
	Kaiser-windowed sinc low-pass, and steps through them with integer
	arithmetic only: the phase never accumulates rounding, and what comes out
	does not depend on how the input was cut into blocks.

	The design is one kernel, stated below. It is linear phase, so its delay
	is the same at every frequency, and that delay is what the wrapper adds to
	the latency it reports.

	The wrapper DLL links neither the engine nor its libraries, so this file
	uses the standard library and Highway's headers, which need no library and
	compile for the instruction set of whichever project includes them.
*/

#pragma once

#include <cstdint>
#include <vector>

namespace eapo::asio
{
	class RateConverter
	{
	public:
		// Everything above the lower of the two Nyquist frequencies (images when
		// going up, aliases when going down) is at least this far below the signal.
		static constexpr double stopbandDb = 150.0;
		// The response is flat up to this fraction of the lower Nyquist frequency:
		// 20 kHz when the lower rate is 44.1 kHz. The stopband begins at that
		// Nyquist frequency itself; nothing is allowed to fold or image.
		static constexpr double passbandEnd = 20000.0 / 22050.0;
		// The reduced ratio's L may not exceed this; 44.1 kHz to 768 kHz needs 2560.
		static constexpr uint32_t maxPhases = 4096;

		// True when both rates are whole numbers of Hz, they differ, and the
		// reduced ratio fits maxPhases.
		static bool supports(double inputRate, double outputRate) noexcept;

		// Builds the coefficients and allocates every buffer. Throws
		// std::invalid_argument for a pair supports() refuses or for zero channels
		// or frames, and std::bad_alloc / std::length_error when storage fails.
		// A failed prepare() leaves the object as it was.
		void prepare(uint32_t channels, double inputRate, double outputRate, uint32_t maxInputFrames);

		// Back to the state right after prepare(): silence in the history, phase 0.
		void reset() noexcept;

		// How many frames the next process() call returns for this many input
		// frames, from the current phase. Integer arithmetic; over any stretch
		// of k * M input frames exactly k * L frames come out.
		uint32_t outputFramesFor(uint32_t inputFrames) const noexcept;
		// The largest value outputFramesFor() can return for maxInputFrames.
		uint32_t maxOutputFrames() const noexcept {return maxOutputFrames_;}

		// Consumes inputFrames (at most maxInputFrames) from every input plane and
		// writes outputFramesFor(inputFrames) frames to every output plane.
		// A null input plane is silence. A null output plane is skipped while its
		// channel's history still advances. Returns the frames written per plane.
		// More than maxInputFrames is refused: nothing is consumed or written and
		// the call returns 0. No allocation, no locks, no exceptions.
		uint32_t process(const double* const* input, uint32_t inputFrames, double* const* output) noexcept;

		// The kernel's delay: an input sample's contribution is centred this many
		// input frames after the output frame that coincides with it in time.
		// Exact for the kernel built by prepare(); 0 before prepare().
		double delayInputFrames() const noexcept {return delayInputFrames_;}
		double delaySeconds() const noexcept {return inputRate_ > 0.0 ? delayInputFrames_ / inputRate_ : 0.0;}

		uint32_t channels() const noexcept {return channels_;}
		uint32_t tapsPerPhase() const noexcept {return taps_;}
		uint32_t phases() const noexcept {return up_;}
		double inputRate() const noexcept {return inputRate_;}
		double outputRate() const noexcept {return outputRate_;}

	private:
		uint32_t channels_ = 0;
		uint32_t maxInputFrames_ = 0;
		uint32_t maxOutputFrames_ = 0;
		uint32_t up_ = 0;                 // L
		uint32_t down_ = 0;               // M
		uint32_t taps_ = 0;               // per phase
		double inputRate_ = 0.0;
		double outputRate_ = 0.0;
		double delayInputFrames_ = 0.0;

		// Position of the next output frame, in 1/L input frames, counted from the
		// first input frame the next process() call will receive: 0 <= position_.
		uint64_t position_ = 0;

		std::vector<double> coefficients_;   // up_ rows of taps_, each row ready for a forward dot product
		std::vector<double> history_;        // per channel: taps_ - 1 carried frames, then the block
	};
}
