/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <vector>

#include "asio/RateConverter.h"

namespace eapo::asio
{
	class RateBridge
	{
	public:
		RateBridge() = default;
		RateBridge(const RateBridge&) = delete;
		RateBridge& operator=(const RateBridge&) = delete;
		RateBridge(RateBridge&&) noexcept = default;
		RateBridge& operator=(RateBridge&&) noexcept = default;

		// Allocates all storage. False channel flags skip their converter;
		// popping those channels writes silence. A failed prepare preserves
		// the previous stream. The period methods below never allocate.
		void prepare(double applicationRate, double deviceRate, uint32_t applicationFrames, uint32_t deviceFrames,
			const std::vector<bool>& openInputs, const std::vector<bool>& openOutputs);
		void reset() noexcept;
		void pushDeviceInput(const double* const* planes) noexcept;
		bool applicationDue() const noexcept;
		void popApplicationInput(double* const* planes) noexcept;
		void pushApplicationOutput(const double* const* planes) noexcept;
		void popDeviceOutput(double* const* planes) noexcept;
		uint32_t inputLatencyFrames() const noexcept {return inputLatency_;}
		uint32_t outputLatencyFrames() const noexcept {return outputLatency_;}
		uint32_t maxCallsPerPeriod() const noexcept {return maxCalls_;}
		// Pops that found fewer frames than they needed and pushes that found
		// too little room. The period protocol keeps it at zero.
		uint64_t shortfalls() const noexcept {return shortfalls_;}

	private:
		struct Queue
		{
			RateConverter converter;
			std::vector<bool> open;
			std::vector<const double*> source;
			std::vector<double*> converted;
			std::vector<double> scratch;
			std::vector<double> samples;
			uint32_t capacity = 0;
			uint32_t available = 0;
			uint32_t first = 0;
			void prepare(double from, double to, uint32_t frames, uint32_t capacityFrames, const std::vector<bool>& opened);
			void reset(uint32_t fill) noexcept;
			bool push(const double* const* planes, uint32_t frames) noexcept;
			bool pop(double* const* planes, uint32_t frames) noexcept;
		};

		Queue input_;
		Queue output_;
		uint32_t applicationFrames_ = 0;
		uint32_t deviceFrames_ = 0;
		uint32_t initialFill_ = 0;
		uint32_t inputLatency_ = 0;
		uint32_t outputLatency_ = 0;
		uint32_t maxCalls_ = 0;
		uint64_t shortfalls_ = 0;
	};
}
