/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include "VSTPluginInstance.h"

namespace vst
{
struct PanelProcessFormat
{
	float sampleRate = 48000.0f;
	int maxBlockFrames = 8192;
};

struct PanelOpenSteps
{
	// Puts the saved state into the instance. Runs under the plug-in call
	// guard, so it holds calls into the plug-in and nothing that owns memory.
	std::function<VSTPluginInstance::StateRestoreResult()> restoreState;
	// Attaches the editor where the caller wants it; false when there is no
	// editor. Runs outside the guard: it is the caller's code (it may build a
	// dialog) and guards its own calls into the plug-in.
	std::function<bool()> startEditor;
};

struct PanelOpenResult
{
	enum class Ending { Opened, RestoreFaulted, EditorRefused };
	Ending ending = Ending::Opened;
	VSTPluginInstance::StateRestoreResult restored;
	// A refused format still allows the editor, but not an audio feed.
	bool prepared = false;
	bool processing = false;
	// audit #669 TD-90: a setup fault leaves no usable instance. An editor refusal does.
	bool detached = false;
};

// audit #566 TD-32: prepare, restore, start the editor, take the lease.
// VST3 setupProcessing is legal only while the processor is deactivated.
// VST2 needs its sample rate and block size before it is resumed.
PanelOpenResult openPanel(VSTPluginInstance& effect, const PanelProcessFormat& format,
	const PanelOpenSteps& steps, VSTPluginInstance::ProcessingLease& lease);
}
