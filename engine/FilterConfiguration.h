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

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "IFilter.h"

class IInputTap;

// The stream facts a FilterConfiguration is built for (audit #250 A2). The
// constructor used to take a FilterEngine* and read exactly these three
// values once; taking the values themselves lets tests build a configuration
// without an engine, a config file or a registry read.
struct EngineStreamFormat
{
	unsigned realChannelCount = 0;
	unsigned outputChannelCount = 0;
	unsigned maxFrameCount = 0;
};

// The channel-inheritance contract (audit #250 A5), which used to exist only
// as an unwritten agreement between FilterEngine::addFilters and
// FilterConfiguration::process:
//
// An empty inChannels/outChannels vector does NOT mean "no channels". It
// means "reuse the pointer set the previous filter left behind" - process()
// simply skips refilling currentSamples/currentSamples2, so they still hold
// the previous filter's channels. addFilters may only emit the empty vector
// when it has proven the reuse is sound: for inChannels, the previous
// filter's published channel set is identical to this filter's selection;
// for outChannels, additionally BOTH filters are in-place, because the
// non-in-place buffer rotation in process() swaps the very pointers an
// empty outChannels would reuse. The previous load's last in-place flag
// deliberately carries into the next load for the same reason.
//
// The four IFilter hooks (getAllChannels/getInPlace/getSelectChannels/
// getNamedChannels) are the third leg of this protocol; their meaning is
// documented at IFilter.h.
struct FilterInfo
{
	std::unique_ptr<IFilter, FilterDeleter> filter;
	bool inPlace = true;
	std::vector<size_t> inChannels;
	std::vector<size_t> outChannels;
	// The filter's type name, for the profiler's scope label. Resolved when the
	// configuration is built rather than in process(): typeid(x).name() allocates
	// inside the CRT the first time it is asked about a type, and process() runs
	// on the audio thread. It was the last first-call allocation left there, and
	// only when profiling was switched on - which is exactly when a first call
	// happens for every filter type at once.
	//
	// Points into the type's static type_info, so it outlives everything here and
	// needs no storage of its own.
	const char* profileLabel = "filter";
};

#pragma AVRT_VTABLES_BEGIN
class FilterConfiguration
{
public:
	// configuredChannelCount includes virtual channels from the parsed graph.
	// The stream's real/output counts are the lower bound, so every caller gets
	// storage that both read() and write() can address.
	FilterConfiguration(const EngineStreamFormat& format, std::vector<std::unique_ptr<FilterInfo>> filterInfos, unsigned configuredChannelCount);
	~FilterConfiguration();

	void read(const double* input, unsigned frameCount);
	// Fused float32 -> double + deinterleave (or planar copy) directly into
	// the internal planar storage. The interleaved variant serves the APO's
	// float32 connection; the float-planar variant serves VoicemeeterClient,
	// and the double-planar variant serves the two ASIO stream processors.
	void readFloatInterleaved(const float* input, unsigned frameCount);
	void readFloatPlanar(const float* const* input, unsigned frameCount);
	void readPlanar(const double* const* input, unsigned frameCount);
	void process(unsigned frameCount, IInputTap* tap = nullptr, uint64_t blockToken = 0);
	// factorTable[i] holds the equal-power crossfade factor for the i-th frame
	// of the transition, precomputed by the engine; i >= transitionLength implies
	// the fade is complete (factor = 1.0). Passing the table avoids a per-frame
	// std::cos call inside the audio hot path.
	unsigned doTransition(FilterConfiguration* nextConfig, unsigned frameCount, unsigned transitionCounter, unsigned transitionLength, const double* factorTable);
	void write(double* output, unsigned frameCount);
	// Fused double -> float32 + interleave (or planar copy) directly from
	// the internal planar storage. Mirrors the readFloat variants; every write
	// surface writes outputChannelCount channels.
	void writeFloatInterleaved(float* output, unsigned frameCount);
	void writeFloatPlanar(float* const* output, unsigned frameCount);
	void writePlanar(double* const* output, unsigned frameCount);
	double** getOutputSamples() {return allSamples.data();}
	bool isEmpty() const;
	// True if every filter in this configuration guarantees silent output for
	// silent input (no cross-block state, no tail). Cached at construction.
	bool isAllStateless() const { return allStateless; }
	// Fixed delay the filter chain adds, in frames: one value per output channel
	// (outputChannelCount of them). Computed at construction after every filter
	// has been initialized and immutable afterward.
	const std::vector<unsigned>& realLatencyByChannel() const { return realLatencyByChannel_; }
	unsigned realLatency() const { return realLatency_; }

private:
	unsigned realChannelCount;
	unsigned outputChannelCount;
	unsigned allChannelCount;
	std::vector<double> allSamplesData;
	std::vector<double> allSamples2Data;
	std::vector<double*> allSamples;
	std::vector<double*> allSamples2;
	std::vector<double*> currentSamples;
	std::vector<double*> currentSamples2;
	std::vector<std::unique_ptr<FilterInfo>> filterInfos;
	std::vector<unsigned> realLatencyByChannel_;
	unsigned realLatency_ = 0;
	bool allStateless = false;
};
#pragma AVRT_VTABLES_END
