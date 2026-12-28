/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

// Also compiled as C++17: Tests/EngineOrchestrationTests/SampleIoTests.cpp
// includes this header and is pinned to /std:c++17 in its project file, the
// standard its throughput bars were calibrated under (audit #348 TD-74). Keep
// it free of C++20-only language and library features.

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "runtime/memory/AlignedMemory.h"

#pragma AVRT_VTABLES_BEGIN
class IFilter
{
public:
	virtual ~IFilter() {}

	// These four hooks drive the channel-inheritance protocol in
	// FilterEngine::addFilters; the full contract (what an empty
	// inChannels/outChannels vector means and when it may be emitted) is
	// documented at FilterInfo in FilterConfiguration.h.

	// request to get all channel names instead of selection
	virtual bool getAllChannels() {return false;}
	// return false to request that output and input do not point to the same memory locations
	virtual bool getInPlace() {return true;}
	// request that the channelNames returned by initialize become the new selection
	virtual bool getSelectChannels() {return false;}
	// Channels the filter's own line names that the selection does not hold
	// (issue #519). Called once, right before initialize(), with the selection
	// the engine is about to hand it; a getAllChannels() filter is not asked.
	// The engine appends the names that exist at this line (device channels and
	// virtual channels created above, selected or not) after the selection,
	// for this filter only: the selection after it is unchanged, and a name
	// that exists nowhere is not appended. Names only, never channel numbers:
	// a number is a position in the selection.
	virtual std::vector<std::wstring> getNamedChannels(const std::vector<std::wstring>& /*selection*/) {return {};}
	// return value is the channelNames vector, which may contain additional or fewer channel names
	//
	// Call contract (audit #348): the engine calls initialize() exactly once
	// per filter object, before the first process(); a configuration reload
	// builds new filter objects instead of re-initializing the old ones. Callers
	// must not initialize an existing filter again.
	virtual std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount, std::vector<std::wstring> channelNames) = 0;
	// The names initialize() returns for channelNames, without setting anything
	// up. A check load (EngineSetup::check) asks this in place of calling
	// initialize(), which may read impulse responses, load plug-ins and start
	// threads. A filter whose initialize() returns other names than it was given
	// overrides this and takes its answer from here, so the two cannot differ.
	virtual std::vector<std::wstring> resultingChannels(const std::vector<std::wstring>& channelNames) const {return channelNames;}
	// frameCount never exceeds the maxFrameCount passed to initialize(); the
	// engine bypasses a host block that violates this contract (audit #467 TD-10).
	virtual void process(double** output, double** input, unsigned frameCount) = 0;

	// Fixed delay this filter adds, in frames. `input` has one value per channel
	// process() reads (same order as its input pointers); `output` has one value
	// per channel process() writes (same order as its output pointers) and
	// arrives pre-filled by the engine with the value that channel already holds,
	// or 0 if no earlier filter wrote it. A filter that delays or mixes channels
	// overrides these values. Called once after initialize(), never on the audio
	// thread.
	// Only delay added as a fixed frame count is reported; the group delay of a
	// filter's own response is not.
	virtual void reportLatency(const std::vector<unsigned>& input, std::vector<unsigned>& output) const {}

	// Returns true if silent input can still produce non-silent output, either because
	// the filter carries cross-block state (BiQuad, Delay, IIR) or because it has a
	// convolution tail (Convolution, GraphicEQ). Conservative default is true so new
	// filters opt out of the silent fast-path explicitly.
	virtual bool producesTailFromSilentInput() const { return true; }

protected:
};
#pragma AVRT_VTABLES_END

struct FilterDeleter
{
	void operator()(IFilter* filter) const;
};

using FilterPtr = std::unique_ptr<IFilter, FilterDeleter>;
using FilterVector = std::vector<FilterPtr>;

template<class T, class... Args>
FilterPtr makeFilter(Args&&... args)
{
	return FilterPtr(AlignedMemory::construct<T>(std::forward<Args>(args)...));
}

inline FilterVector singleFilter(FilterPtr filter)
{
	FilterVector filters;
	filters.push_back(std::move(filter));
	return filters;
}
