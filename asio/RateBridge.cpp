/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/RateBridge.h"
#include "asio/RatePlan.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace eapo::asio
{
	namespace
	{
		uint32_t checkedFrames(double frames)
		{
			if (!std::isfinite(frames) || frames < 0.0 || frames > (std::numeric_limits<uint32_t>::max)())
				throw std::invalid_argument("Rate bridge frame count is too large");
			return static_cast<uint32_t>(std::ceil(frames));
		}
	}

	void RateBridge::Queue::prepare(double from, double to, uint32_t frames, uint32_t capacityFrames,
		const std::vector<bool>& opened)
	{
		open = opened;
		capacity = capacityFrames;
		const size_t count = static_cast<size_t>(std::count(open.begin(), open.end(), true));
		// A zero-channel direction still needs the exact converter phase for
		// scheduling. Its dummy plane is null, so no FIR dot products are done.
		converter.prepare(static_cast<uint32_t>((std::max)(size_t(1), count)), from, to, frames);
		source.resize((std::max)(size_t(1), count), nullptr);
		converted.resize((std::max)(size_t(1), count), nullptr);
		if (count > samples.max_size() / capacity || count > scratch.max_size() / converter.maxOutputFrames())
			throw std::invalid_argument("Rate bridge channel storage is too large");
		scratch.resize(count * converter.maxOutputFrames());
		samples.resize(count * capacity);
		for (size_t channel = 0; channel < count; channel++)
			converted[channel] = scratch.data() + channel * converter.maxOutputFrames();
	}

	void RateBridge::Queue::reset(uint32_t fill) noexcept
	{
		converter.reset();
		std::fill(samples.begin(), samples.end(), 0.0);
		first = 0;
		available = fill;
	}

	bool RateBridge::Queue::push(const double* const* planes, uint32_t frames) noexcept
	{
		size_t packed = 0;
		for (size_t channel = 0; channel < open.size(); channel++)
		{
			if (open[channel])
				source[packed++] = planes != nullptr ? planes[channel] : nullptr;
		}
		const uint32_t produced = converter.process(source.data(), frames, converted.data());
		// prepare() reserves the largest queue occupancy plus one app buffer, so
		// the period protocol always has room. Should that ever be wrong, the
		// frames that do not fit are dropped and counted rather than written
		// over unread ones.
		const uint32_t kept = (std::min)(produced, capacity - available);
		const uint32_t tail = static_cast<uint32_t>((static_cast<uint64_t>(first) + available) % capacity);
		const uint32_t contiguous = (std::min)(kept, capacity - tail);
		for (size_t channel = 0; channel < packed; channel++)
		{
			const size_t offset = channel * capacity;
			std::copy_n(converted[channel], contiguous, samples.begin() + offset + tail);
			std::copy_n(converted[channel] + contiguous, kept - contiguous, samples.begin() + offset);
		}
		available += kept;
		return kept == produced;
	}

	bool RateBridge::Queue::pop(double* const* planes, uint32_t frames) noexcept
	{
		const uint32_t taken = (std::min)(frames, available);
		size_t packed = 0;
		for (size_t channel = 0; channel < open.size(); channel++)
		{
			double* const plane = planes != nullptr ? planes[channel] : nullptr;
			if (plane != nullptr)
			{
				if (open[channel])
				{
					const uint32_t contiguous = (std::min)(taken, capacity - first);
					const size_t offset = packed * capacity;
					std::copy_n(samples.begin() + offset + first, contiguous, plane);
					std::copy_n(samples.begin() + offset, taken - contiguous, plane + contiguous);
					std::fill_n(plane + taken, frames - taken, 0.0);
				}
				else
					std::fill_n(plane, frames, 0.0);
			}
			if (open[channel])
				packed++;
		}
		first = static_cast<uint32_t>((static_cast<uint64_t>(first) + taken) % capacity);
		available -= taken;
		return taken == frames;
	}

	void RateBridge::prepare(double applicationRate, double deviceRate, uint32_t applicationFrames,
		uint32_t deviceFrames, const std::vector<bool>& openInputs, const std::vector<bool>& openOutputs)
	{
		if (!rateplan::convertible(applicationRate, deviceRate)
			|| applicationFrames == 0 || deviceFrames == 0 || (openInputs.empty() && openOutputs.empty()))
			throw std::invalid_argument("Unsupported rate bridge format");
		RateBridge prepared;
		prepared.applicationFrames_ = applicationFrames;
		prepared.deviceFrames_ = deviceFrames;
		prepared.initialFill_ = openOutputs.empty() ? 0 : checkedFrames(static_cast<double>(applicationFrames) + 2.0);
		const double inputBlock = std::ceil(deviceFrames * applicationRate / deviceRate);
		const double outputBlock = std::ceil(applicationFrames * deviceRate / applicationRate);
		// Input: initial fill, one device delivery, and an app block of headroom.
		// Output: less than one device period, one conversion, and one extra
		// converted app block. Bounds also cover the converter's ceil phase.
		prepared.input_.prepare(deviceRate, applicationRate, deviceFrames,
			checkedFrames(prepared.initialFill_ + inputBlock + 2.0 * applicationFrames), openInputs);
		prepared.output_.prepare(applicationRate, deviceRate, applicationFrames,
			checkedFrames(deviceFrames + 2.0 * outputBlock), openOutputs);
		prepared.inputLatency_ = openInputs.empty() ? 0 : checkedFrames(
			std::ceil(prepared.input_.converter.delayInputFrames() * applicationRate / deviceRate) + prepared.initialFill_);
		// The output queue starts empty and the device takes it in order, so
		// application frame a always lands on device frame a * R / appRate plus
		// the kernel's delay. The application's time stamps use that same
		// mapping, so what the queue holds at any moment is already in them;
		// adding it here would report up to a device period too much. The input
		// queue's silent fill is not in the mapping and stays in its figure.
		prepared.outputLatency_ = openOutputs.empty() ? 0 : checkedFrames(
			std::ceil(prepared.output_.converter.delayInputFrames()));
		prepared.maxCalls_ = checkedFrames(std::ceil((deviceFrames + 1.0) * applicationRate / deviceRate / applicationFrames) + 1.0);
		prepared.reset();
		*this = std::move(prepared);
	}

	void RateBridge::reset() noexcept
	{
		input_.reset(initialFill_);
		output_.reset(0);
		shortfalls_ = 0;
	}

	void RateBridge::pushDeviceInput(const double* const* planes) noexcept
	{
		if (!input_.open.empty() && !input_.push(planes, deviceFrames_))
			shortfalls_++;
	}

	bool RateBridge::applicationDue() const noexcept
	{
		return !output_.open.empty() ? output_.available < deviceFrames_
			: applicationFrames_ != 0 && input_.available >= applicationFrames_;
	}

	void RateBridge::popApplicationInput(double* const* planes) noexcept
	{
		if (!input_.open.empty() && !input_.pop(planes, applicationFrames_))
			shortfalls_++;
	}

	void RateBridge::pushApplicationOutput(const double* const* planes) noexcept
	{
		if (!output_.open.empty() && !output_.push(planes, applicationFrames_))
			shortfalls_++;
	}

	void RateBridge::popDeviceOutput(double* const* planes) noexcept
	{
		if (!output_.open.empty() && !output_.pop(planes, deviceFrames_))
			shortfalls_++;
	}
}
