/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "PluginOpening.h"

namespace vst
{
PluginLoad loadPlugin(const std::wstring& libraryPath, const JudgedPath& file, const FaultKey::State& state)
{
	PluginLoad load;
	load.key = FaultKey(file, {}, {}).withState(state);
	load.quarantined = load.key.quarantined();
	if (!load.quarantined)
	{
		auto loaded = VSTPluginLibrary::load(libraryPath, &file);
		load.library = std::move(loaded.library);
		load.status = loaded.status;
	}
	return load;
}

InstanceOpening openInstance(const std::shared_ptr<VSTPluginLibrary>& library, const FaultKey& key,
	VSTPluginInstance::ProcessLevel level, const BringUpPlan& plan)
{
	InstanceOpening opening;
	if (key.quarantined())
	{
		opening.result.failure = BringUpFailure::Refused;
		return opening;
	}
	opening.instance = VSTPluginInstance::create(library, level, key);
	opening.result = bringUpInstance(*opening.instance, plan);
	return opening;
}
}
