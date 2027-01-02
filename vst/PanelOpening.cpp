/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "PanelOpening.h"
#include "InstanceBringUp.h"
#include "PluginCallGuard.h"

namespace vst
{
PanelOpenResult openPanel(VSTPluginInstance& effect, const PanelProcessFormat& format,
	const PanelOpenSteps& steps, VSTPluginInstance::ProcessingLease& lease)
{
	PanelOpenResult result;
	const ProcessingSetup setup{format.sampleRate, format.maxBlockFrames, VSTPluginInstance::InputWidth::Float,
		{}, [&](VSTPluginInstance&) { return steps.restoreState(); }, false, true,
		[&](const wchar_t* reason) { result.restored.reason = reason; }};
	const auto broughtUp = bringUpInstance(effect, {false, nullptr, &setup});
	result.prepared = broughtUp.prepared;
	if (!broughtUp)
	{
		result.ending = PanelOpenResult::Ending::RestoreFaulted;
		result.detached = broughtUp.containedByInstance;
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
