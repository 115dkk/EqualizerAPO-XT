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

#include "stdafx.h"
#include <algorithm>
#include <cstring>

#include "diagnostics/performance/PerfProfile.h"
#include "dsp/MxcsrGuard.h"
#include "FilterEngine.h"
#include "IInputTap.h"
#include "runtime/concurrency/CorePlacement.h"
#include "platform/SteadyClock.h"
// Filter factory headers intentionally omitted: the factories self-register and
// are pulled into the link via /WHOLEARCHIVE in the consumers; this hot-path TU
// names none of them (see FilterEngine.Configuration.cpp). The muparserx and
// registry/file helpers are omitted too: this TU never touches the parser or
// configuration loading.

#include "hwy/highway.h"

namespace hn = hwy::HWY_NAMESPACE;

#pragma AVRT_CODE_BEGIN

namespace
{
#ifdef _WIN32
	struct ProcessorFloorTiming
	{
		bool enabled;
		int64_t start;
		uint64_t budget;

		ProcessorFloorTiming(bool measure, unsigned frames, int64_t frequency, float rate) noexcept
			: enabled(measure && frequency > 0 && rate > 0 && frames > 0),
			  start(enabled ? platform::steadyTicks() : 0),
			  budget(enabled ? static_cast<uint64_t>(static_cast<double>(frames) * frequency / rate) : 0)
		{
		}

		~ProcessorFloorTiming()
		{
			if (!enabled)
				return;
			const int64_t end = platform::steadyTicks();
			if (end >= start)
				eapo::power::ProcessorFloor::noteBlock(static_cast<uint64_t>(end - start), budget);
		}
	};
#endif

	template <typename Sample>
	void bypassInterleaved(Sample* output, Sample* input, unsigned inputChannelCount,
		unsigned outputChannelCount, unsigned frameCount)
	{
		if (frameCount == 0 || outputChannelCount == 0)
			return;

		if (inputChannelCount == outputChannelCount)
		{
			if (input != output)
			{
				const size_t sampleCount = static_cast<size_t>(frameCount) * outputChannelCount;
				std::memmove(output, input, sampleCount * sizeof(Sample));
			}
			return;
		}

		const unsigned copiedChannelCount = (std::min)(inputChannelCount, outputChannelCount);
		// Equal layouts and zero outputs returned above, so a remaining mono input
		// necessarily expands to at least stereo. Same rule as the configured
		// path's upmix in FilterConfiguration::process(), which documents why
		// (Windows would upmix mono to stereo itself if no APO were present).
		const bool copyMonoToStereo = inputChannelCount == 1;
		auto adaptFrame = [&](unsigned frame) {
			Sample* outputFrame = output + static_cast<size_t>(frame) * outputChannelCount;
			Sample* inputFrame = input + static_cast<size_t>(frame) * inputChannelCount;
			if (copiedChannelCount != 0)
			{
				std::memmove(outputFrame, inputFrame,
					static_cast<size_t>(copiedChannelCount) * sizeof(Sample));
			}
			unsigned initializedChannelCount = copiedChannelCount;
			if (copyMonoToStereo)
			{
				outputFrame[1] = outputFrame[0];
				initializedChannelCount = 2;
			}
			std::fill(outputFrame + initializedChannelCount,
				outputFrame + outputChannelCount, static_cast<Sample>(0));
		};

		if (input == output && outputChannelCount > inputChannelCount)
		{
			for (unsigned frame = frameCount; frame-- > 0;)
				adaptFrame(frame);
		}
		else
		{
			for (unsigned frame = 0; frame < frameCount; ++frame)
				adaptFrame(frame);
		}
	}


	template <typename Sample>
	void bypassPlanar(Sample** output, Sample** input, unsigned inputChannelCount,
		unsigned outputChannelCount, unsigned frameCount)
	{
		const unsigned copiedChannelCount = (std::min)(inputChannelCount, outputChannelCount);
		const size_t channelBytes = static_cast<size_t>(frameCount) * sizeof(Sample);
		for (unsigned channel = 0; channel < copiedChannelCount; ++channel)
		{
			if (output[channel] != input[channel])
				std::memmove(output[channel], input[channel], channelBytes);
		}

		unsigned initializedChannelCount = copiedChannelCount;
		// Same mono -> stereo rule as the interleaved bypass above and the
		// configured path in FilterConfiguration::process().
		if (inputChannelCount == 1 && outputChannelCount >= 2)
		{
			if (output[1] != output[0])
				std::memmove(output[1], output[0], channelBytes);
			initializedChannelCount = 2;
		}
		for (unsigned channel = initializedChannelCount; channel < outputChannelCount; ++channel)
			std::fill_n(output[channel], frameCount, static_cast<Sample>(0));
	}

	// Per-layout I/O policy for FilterEngine::processImpl below. Only the bypass
	// copy and the configuration read/write entry points differ per layout;
	// the hot-swap/transition choreography lives once in processImpl. The
	// PerfScope labels are carried per trait (the double paths deliberately
	// use the same read label for the current and the next configuration).
	struct FloatInterleavedIo
	{
		static constexpr const char* totalLabel = "FilterEngine::process(float interleaved)";
		// Fused float32 -> double + deinterleave directly into planar storage.
		static constexpr const char* readCurrentLabel = "FilterConfiguration::readFloatInterleaved(current)";
		static constexpr const char* readNextLabel = "FilterConfiguration::readFloatInterleaved(next)";
		static constexpr const char* writeLabel = "FilterConfiguration::writeFloatInterleaved";

		static void bypass(float* output, float* input, unsigned inputChannelCount,
			unsigned outputChannelCount, unsigned frameCount)
		{
			bypassInterleaved(output, input, inputChannelCount, outputChannelCount, frameCount);
		}
		// const because that is what readFloatInterleaved takes. cppcheck could not
		// see this until the include moved into the same folder and started
		// resolving; the reading side of an IO policy never writes to its input.
		static void read(FilterConfiguration& config, const float* input, unsigned frameCount)
		{
			config.readFloatInterleaved(input, frameCount);
		}
		static void write(FilterConfiguration& config, float* output, unsigned frameCount)
		{
			config.writeFloatInterleaved(output, frameCount);
		}
	};


	struct FloatPlanarIo
	{
		static constexpr const char* totalLabel = "FilterEngine::process(float planar)";
		// Fused float32 -> double directly into planar storage; no intermediate
		// copy.
		static constexpr const char* readCurrentLabel = "FilterConfiguration::readFloatPlanar(current)";
		static constexpr const char* readNextLabel = "FilterConfiguration::readFloatPlanar(next)";
		static constexpr const char* writeLabel = "FilterConfiguration::writeFloatPlanar";

		static void bypass(float** output, float** input, unsigned inputChannelCount,
			unsigned outputChannelCount, unsigned frameCount)
		{
			bypassPlanar(output, input, inputChannelCount, outputChannelCount, frameCount);
		}
		static void read(FilterConfiguration& config, float** input, unsigned frameCount)
		{
			config.readFloatPlanar(input, frameCount);
		}
		static void write(FilterConfiguration& config, float** output, unsigned frameCount)
		{
			config.writeFloatPlanar(output, frameCount);
		}
	};

	struct DoublePlanarIo
	{
		static constexpr const char* totalLabel = "FilterEngine::process(double planar)";
		static constexpr const char* readCurrentLabel = "FilterConfiguration::readPlanar(current)";
		static constexpr const char* readNextLabel = "FilterConfiguration::readPlanar(next)";
		static constexpr const char* writeLabel = "FilterConfiguration::writePlanar";

		static void bypass(double** output, double** input, unsigned inputChannelCount,
			unsigned outputChannelCount, unsigned frameCount)
		{
			bypassPlanar(output, input, inputChannelCount, outputChannelCount, frameCount);
		}
		static void read(FilterConfiguration& config, double** input, unsigned frameCount)
		{
			config.readPlanar(input, frameCount);
		}
		static void write(FilterConfiguration& config, double** output, unsigned frameCount)
		{
			config.writePlanar(output, frameCount);
		}
	};

	struct DoubleInterleavedIo
	{
		static constexpr const char* totalLabel = "FilterEngine::process(double interleaved)";
		static constexpr const char* readCurrentLabel = "FilterConfiguration::read(interleaved)";
		static constexpr const char* readNextLabel = "FilterConfiguration::read(interleaved)";
		static constexpr const char* writeLabel = "FilterConfiguration::write(interleaved)";

		static void bypass(double* output, double* input, unsigned inputChannelCount,
			unsigned outputChannelCount, unsigned frameCount)
		{
			bypassInterleaved(output, input, inputChannelCount, outputChannelCount, frameCount);
		}
		static void read(FilterConfiguration& config, double* input, unsigned frameCount)
		{
			config.read(input, frameCount);
		}
		static void write(FilterConfiguration& config, double* output, unsigned frameCount)
		{
			config.write(output, frameCount);
		}
	};

}

// The single hot-path choreography behind all four public overloads: null and
// empty-config bypass, current-config pass, crossfade into a pending next
// configuration, write-back, transition bookkeeping. Validated against the
// audio regression references and EngineOrchestrationTests, which pin the
// crossfade behavior sample-by-sample.
template <typename IoTraits, typename SampleType>
void FilterEngine::processImpl(SampleType output, SampleType input, unsigned frameCount)
{
#ifdef _WIN32
	const ProcessorFloorTiming floorTiming(processorFloorTiming.load(std::memory_order_relaxed),
		frameCount, performanceFrequency, sampleRate);
#endif
	eapo::rt::CorePlacement::applyToCurrentThread();
	// A driver block larger than the size announced at initialize() cannot enter
	// fixed-size configuration or filter storage. Passing it through is safe for
	// every layout; chunking is not (audit #467 TD-10).
	if (frameCount > maxFrameCount)
	{
		lastOversizedFrameCount.store(frameCount, std::memory_order_relaxed);
		lastOversizedMaxFrameCount.store(maxFrameCount, std::memory_order_relaxed);
		oversizedBlockCount.fetch_add(1, std::memory_order_relaxed);
		IoTraits::bypass(output, input, realChannelCount, outputChannelCount, frameCount);
		return;
	}

	const uint64_t blockToken = ++processBlockCounter;
	IInputTap* const tap = inputTap.load(std::memory_order_acquire);
	PerfScope _eapo_total(IoTraits::totalLabel);
	MxcsrFtzDazGuard _mxcsrGuard;

	FilterConfigurationPtr& currentConfig = configChannel.current();
	if (currentConfig == nullptr)
	{
		// initialize() can finish without loading any configuration (unreadable
		// ConfigPath with no custom path, or an empty path value), and the APO
		// can call process() before initialize(). Treat both like the
		// empty-config bypass below instead of dereferencing null.
		IoTraits::bypass(output, input, realChannelCount, outputChannelCount, frameCount);
		return;
	}

	if (tap == nullptr && currentConfig->isEmpty() && !configChannel.hasPending())
	{
		// A render APO can legitimately receive fewer channels than the endpoint
		// exposes. Preserve the real input channels and initialize every output even
		// when no filter is active; the adapter also handles exact in-place buffers.
		IoTraits::bypass(output, input, realChannelCount, outputChannelCount, frameCount);
		return;
	}

	{
		PerfScope _ps(IoTraits::readCurrentLabel);
		IoTraits::read(*currentConfig, input, frameCount);
	}
	{
		PerfScope _ps("FilterConfiguration::process(current)");
		currentConfig->process(frameCount, tap, blockToken);
	}

	if (configChannel.hasPending())
	{
		FilterConfigurationPtr& nextConfig = configChannel.pending();
		{
			PerfScope _ps(IoTraits::readNextLabel);
			IoTraits::read(*nextConfig, input, frameCount);
		}
		{
			PerfScope _ps("FilterConfiguration::process(next)");
			nextConfig->process(frameCount, tap, blockToken);
		}
		PerfScope _ps("FilterConfiguration::doTransition");
		transitionCounter = currentConfig->doTransition(nextConfig.get(), frameCount, transitionCounter, transitionLength, transitionFactorTable.data());
	}

	{
		PerfScope _ps(IoTraits::writeLabel);
		IoTraits::write(*currentConfig, output, frameCount);
	}

	finishTransitionIfReady();
}

void FilterEngine::noteHostBlock(int64_t entryTicks, int64_t exitTicks, unsigned frameCount) noexcept
{
	hostBlockTiming.observe(entryTicks, exitTicks, frameCount, sampleRate, performanceFrequency);
}

// Process interleaved audio (float*)
void FilterEngine::process(float* output, float* input, unsigned frameCount)
{
	processImpl<FloatInterleavedIo>(output, input, frameCount);
}


// Process non-interleaved audio (float**): per-channel pointer arrays from
// VoicemeeterClient.
void FilterEngine::process(float** output, float** input, unsigned frameCount)
{
	processImpl<FloatPlanarIo>(output, input, frameCount);
}

// Process interleaved audio (double*) - native double precision without conversion
void FilterEngine::process(double* output, double* input, unsigned frameCount)
{
	processImpl<DoubleInterleavedIo>(output, input, frameCount);
}

// Process non-interleaved audio (double**): per-channel pointer arrays from
// the ASIO stream processors (EngineHostCore, InProcProcessor).
void FilterEngine::process(double** output, double** input, unsigned frameCount)
{
	processImpl<DoublePlanarIo>(output, input, frameCount);
}

// Realtime transition bookkeeping and the silence-skip query live with the
// hot path they belong to (moved from FilterEngine.Runtime.cpp and
// FilterEngine.cpp, audit #275 A6).
void FilterEngine::finishTransitionIfReady()
{
	// ConfigSwapChannel's acquire load observes the producer's fully-constructed
	// configuration before it is dereferenced on ARM64.
	if (configChannel.hasPending() && transitionCounter >= transitionLength)
	{
		configChannel.completeTransition();
		FilterConfigurationPtr& currentConfig = configChannel.current();
		realLatency.store(currentConfig ? currentConfig->realLatency() : 0,
			std::memory_order_relaxed);
		transitionCounter = 0;
	}
}

bool FilterEngine::hasStatefulOrTailFilters() const
{
	const IInputTap* const tap = inputTap.load(std::memory_order_acquire);
	if (tap != nullptr && tap->mayAddAudio())
		return true;
	if (configChannel.hasPending())
		return true;
	const FilterConfigurationPtr& currentConfig = configChannel.current();
	if (!currentConfig)
		return true;
	if (currentConfig->isEmpty())
		return false;
	return !currentConfig->isAllStateless();
}
#pragma AVRT_CODE_END
