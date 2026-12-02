/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "PanelOpening.h"
#include "PluginCallGuard.h"

namespace vst
{
PanelOpenResult openPanel(VSTPluginInstance& effect, const PanelProcessFormat& format,
	const PanelOpenSteps& steps, VSTPluginInstance::ProcessingLease& lease)
{
	PanelOpenResult result;
	pluginCallGuarded([&] {
		result.prepared = effect.prepareForProcessing(format.sampleRate, format.maxBlockFrames,
			VSTPluginInstance::InputWidth::Float);
	});
	if (!pluginCallGuarded(steps.restoreState))
	{
		result.ending = PanelOpenResult::Ending::RestoreFaulted;
		return result;
	}
	// Not under the guard: the step is the caller's own code and may build
	// widgets, which a structured exception would leave half constructed. It
	// guards the calls it makes into the plug-in itself.
	if (!steps.startEditor())
	{
		result.ending = PanelOpenResult::Ending::EditorRefused;
		return result;
	}
	pluginCallGuarded([&] { result.processing = lease.acquire(&effect); });
	return result;
}
}
