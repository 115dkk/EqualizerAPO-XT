/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "vst/FaultQuarantine.h"
#include "vst/PanelOpening.h"
#include "vst/PluginCallGuard.h"
#include "vst/VSTStateSemantic.h"
#include "VstChunkState.h"

// audit #669 TD-90: the session owns the wrapper, but a detached wrapper
// has no plug-in left. The panel may restore edits made since the load.
template<class ReleaseBorrowers>
bool discardDetachedPanelInstance(VSTPluginInstancePtr& effect, const vst::FaultKey& loadedKey,
	const std::wstring& chunk, const std::unordered_map<std::wstring, float>& parameters,
	const ReleaseBorrowers& releaseBorrowers)
{
	if (!effect || !effect->detached())
		return false;
	loadedKey.withState({chunk, parameters}).record();
	releaseBorrowers();
	effect.reset();
	return true;
}

// Widget-free so the same boundary used by both panel hosts is testable.
template<class Call>
bool vstPanelCallGuarded(const Call& call)
{
	// A plug-in can raise an AV while restoring state or opening its editor.
	// testGuardedPanelFaults uses TestVst2Plugin's state/editor fault modes;
	// both dialog and embedded callers must contain it (audit #467 TD-20).
	// A caught overflow consumes the thread's guard page; re-arm it after SEH unwinds.
	bool result = false;
	return pluginCallGuarded([&] { result = call(); }) && result;
}

inline bool vstPanelFeedLayout(VSTPluginInstance& effect, VSTPluginInstance::NegotiationResult& layout)
{
	// Keep the card's accepted buses; a zero automatic width only validates
	// the current layout before any preview buffers are allocated.
	VSTPluginInstance::NegotiationRequest request;
	request.channelCount = 0;
	return vstPanelCallGuarded([&] {
		layout = effect.negotiate(request);
		return layout.accepted;
	}) && layout.inputs > 0 && layout.outputs > 0;
}

struct VstPanelReadback
{
	void captureSemanticBaseline(const VSTPluginInstance& effect)
	{
		semanticStateAvailable = vstPanelCallGuarded([&] {
			return effect.readWritableParameterValues(committedWritableParameters);
		});
		committedParameterEditSequence = effect.parameterEditSequence();
	}

	bool readAndStore(const VSTPluginInstance& effect, std::wstring& currentChunkData,
		std::unordered_map<std::wstring, float>& currentParamMap, bool forceRawState)
	{
		std::wstring newChunkData;
		std::unordered_map<std::wstring, float> newParamMap;
		VSTPluginInstance::WritableParameterValues writableParameters;
		bool newSemanticStateAvailable = false;
		const bool readResult = vstPanelCallGuarded([&] {
			if (!effect.readFromEffect(newChunkData, newParamMap))
				return false;
			newSemanticStateAvailable = effect.readWritableParameterValues(writableParameters);
			return true;
		});
		if (!readResult || effect.detached())
			return false;
		const uint64_t editSequence = effect.parameterEditSequence();
		// Some plug-ins (Kilohearts) write their state as a ZIP archive anew on
		// every read, so only its file times move. Compared byte for byte, that
		// rewrote the line and marked the document unsaved every second or two
		// with nothing touched (#459); the stored chunk stays as it was.
		const bool rawStateChanged = !vstChunksEquivalent(newChunkData, currentChunkData)
			|| newParamMap != currentParamMap;
		if (!vststate::shouldStore(rawStateChanged,
			semanticStateAvailable && newSemanticStateAvailable,
			committedWritableParameters, writableParameters,
			committedParameterEditSequence, editSequence, forceRawState))
			return false;

		currentChunkData = std::move(newChunkData);
		currentParamMap = std::move(newParamMap);
		committedWritableParameters = std::move(writableParameters);
		committedParameterEditSequence = editSequence;
		semanticStateAvailable = newSemanticStateAvailable;
		return true;
	}

private:
	VSTPluginInstance::WritableParameterValues committedWritableParameters;
	uint64_t committedParameterEditSequence = 0;
	bool semanticStateAvailable = false;
};
