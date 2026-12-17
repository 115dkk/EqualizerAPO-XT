/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "vst/FaultQuarantine.h"
#include "vst/PanelOpening.h"
#include "vst/PluginCallGuard.h"

// audit #669 TD-90: the session owns the wrapper, but a detached wrapper
// has no plug-in left. The panel may restore edits made since the load.
inline bool discardDetachedPanelInstance(const vst::PanelOpenResult& result, VSTPluginInstancePtr& effect,
	const vst::FaultKey& loadedKey, const std::wstring& chunk, const std::unordered_map<std::wstring, float>& parameters)
{
	if (!result.detached)
		return false;
	effect.reset();
	loadedKey.withState({chunk, parameters}).record();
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
