// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <ostream>

#include "SessionCore.h"

namespace eapo::session
{
// JNI serialization kept independent of JNI/AAudio so the wire keys can be tested.
// The caller supplies a classic-locale stream with boolalpha and the object braces.
inline void writeSessionStatsJson(std::ostream& json, const SessionStats& s)
{
	json << "\"ringFillFrames\":" << s.ringFillFrames
		<< ",\"correctionPpm\":" << s.correctionPpm
		<< ",\"bufferedFrames\":" << s.bufferedFrames
		<< ",\"underruns\":" << s.underruns
		<< ",\"overruns\":" << s.overruns
		<< ",\"producerDroppedFrames\":" << s.producerDroppedFrames
		<< ",\"framesRendered\":" << s.framesRendered
		<< ",\"engineLatencyFrames\":" << s.engineLatencyFrames
		<< ",\"lastRenderUs\":" << s.lastRenderUs
		<< ",\"worstRenderUs\":" << s.worstRenderUs
		<< ",\"configLoaded\":" << s.configLoaded
		<< ",\"configGeneration\":" << s.configGeneration
		<< ",\"primed\":" << s.primed
		<< ",\"targetFrames\":" << s.targetFrames
		<< ",\"outputSampleRate\":" << s.outputSampleRate
		<< ",\"maxBlockFrames\":" << s.maxBlockFrames
		<< ",\"invalidCallbacks\":" << s.invalidCallbacks
		<< ",\"inputPeak\":" << s.inputPeak
		<< ",\"outputPeak\":" << s.outputPeak
		<< ",\"resyncs\":" << s.resyncs
		<< ",\"staleFramesDropped\":" << s.staleFramesDropped;
}
}
