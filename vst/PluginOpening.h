/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "InstanceBringUp.h"
#include "VSTPluginLibrary.h"

// How every host opens a plug-in for a saved state: ask the quarantine, load
// the module, create the instance, bring it up. What dies on the way is recorded
// where it dies, the module by its library and the rest by the instance, so no
// caller has a fault to record.
//
// The calls are two because the Editor cannot make one: it loads on its loader
// thread and creates on the UI thread, once for every row that waited for the
// load. The engine makes both on the thread that loads the configuration and the
// edit server both on its UI thread. Neither call chooses a thread.
namespace vst
{
struct PluginLoad
{
	std::shared_ptr<VSTPluginLibrary> library;
	AbstractLibrary::InitializeResult status = AbstractLibrary::InitializeResult::LoadingFailed;
	// The module and the state; openInstance takes it.
	FaultKey key;
	// The state or the module died before. The file was not touched.
	bool quarantined = false;
	bool succeeded() const { return AbstractLibrary::succeeded(status); }
};
// The caller judged the file by its own rules and keeps it pinned for the call.
PluginLoad loadPlugin(const std::wstring& libraryPath, const JudgedPath& file, const FaultKey::State& state);

struct InstanceOpening
{
	// Null when the state died since the load. A failed bring-up leaves the
	// instance here, detached if the plug-in died in it.
	VSTPluginInstancePtr instance;
	BringUpResult result;
};
InstanceOpening openInstance(const std::shared_ptr<VSTPluginLibrary>& library, const FaultKey& key,
	VSTPluginInstance::ProcessLevel level, const BringUpPlan& plan = {});
}
