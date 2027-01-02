/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "vst/PanelOpening.h"
#include "vst/PluginCallGuard.h"
#include "vst/VSTStateSemantic.h"
#include "VstChunkState.h"

// audit #669 TD-90: the session owns the wrapper, but a detached wrapper
// has no plug-in left.
template<class ReleaseBorrowers>
bool discardDetachedPanelInstance(VSTPluginInstancePtr& effect, const ReleaseBorrowers& releaseBorrowers)
{
	if (!effect || !effect->detached())
		return false;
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
	VSTPluginInstance::StateRestoreResult restore(VSTPluginInstance& effect, const std::wstring& chunk,
		const std::unordered_map<std::wstring, float>& params)
	{
		const auto restored = effect.writeToEffect(chunk, params);
		refused = !restored;
		semanticStateAvailable = vstPanelCallGuarded([&] {
			return effect.readWritableParameterValues(committedWritableParameters);
		});
		// What the plug-in opened with, not the refused line, is the reference for
		// the first real edit (audit #711 TD-216). Beside writable parameters it
		// counts only if two reads agree: some states change with every read.
		openingChunk.clear();
		openingParams.clear();
		rawBaselineAvailable = refused && effect.readFromEffect(openingChunk, openingParams)
			&& (!semanticStateAvailable || opensAlikeTwice(effect));
		committedParameterEditSequence = effect.parameterEditSequence();
		return restored;
	}

	bool restoreRefused() const { return refused; }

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
		const bool semantic = semanticStateAvailable && newSemanticStateAvailable;
		if (refused && !semantic && !rawBaselineAvailable)
			return false;
		const bool rawStateChanged = !vstChunksEquivalent(newChunkData, rawBaselineAvailable ? openingChunk : currentChunkData)
			|| newParamMap != (rawBaselineAvailable ? openingParams : currentParamMap);
		if (!vststate::shouldStore(rawStateChanged,
			semantic,
			committedWritableParameters, writableParameters,
			committedParameterEditSequence, editSequence, forceRawState && (!refused || rawBaselineAvailable)))
			return false;

		refused = false;
		rawBaselineAvailable = false;
		currentChunkData = std::move(newChunkData);
		currentParamMap = std::move(newParamMap);
		committedWritableParameters = std::move(writableParameters);
		committedParameterEditSequence = editSequence;
		semanticStateAvailable = newSemanticStateAvailable;
		return true;
	}

private:
	bool opensAlikeTwice(const VSTPluginInstance& effect) const
	{
		std::wstring chunk;
		std::unordered_map<std::wstring, float> params;
		return effect.readFromEffect(chunk, params) && vstChunksEquivalent(chunk, openingChunk) && params == openingParams;
	}

	bool refused = false;
	bool rawBaselineAvailable = false;
	std::wstring openingChunk;
	std::unordered_map<std::wstring, float> openingParams;
	VSTPluginInstance::WritableParameterValues committedWritableParameters;
	uint64_t committedParameterEditSequence = 0;
	bool semanticStateAvailable = false;
};
