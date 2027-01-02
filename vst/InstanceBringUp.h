/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "VSTPluginInstance.h"

namespace vst
{
struct ProcessingSetup
{
	float sampleRate = 0.0f;
	int blockFrames = 0;
	VSTPluginInstance::InputWidth width = VSTPluginInstance::InputWidth::Double;
	std::shared_ptr<VSTPluginInstance::ProcessingWorkspace> workspace;
	// Empty for a caller without a saved state.
	std::function<VSTPluginInstance::StateRestoreResult(VSTPluginInstance&)> restore;
	bool start = false;
	// A panel still opens without a feed. The engine logs a refused state
	// once per line and starts with the plug-in's defaults.
	bool allowUnprepared = false;
	std::function<void(const wchar_t*)> onRestoreRefused;
};

struct InstanceMetadata
{
	int inputs = 0;
	int outputs = 0;
	int latency = 0;
};

struct BringUpPlan
{
	// Split instances need the negotiated widths before workspace setup;
	// a panel may prepare an already initialized instance repeatedly.
	bool initialize = true;
	const VSTPluginInstance::NegotiationRequest* negotiation = nullptr;
	const ProcessingSetup* processing = nullptr;
	InstanceMetadata* metadata = nullptr;
};

enum class BringUpStep { Initialize, Negotiate, Prepare, Restore, Start, Metadata };
enum class BringUpFailure { None, Refused, StructuredException, StackOverflow, CppException };

struct BringUpResult
{
	BringUpStep step = BringUpStep::Initialize;
	BringUpFailure failure = BringUpFailure::None;
	bool prepared = false;
	bool containedByInstance = false;
	unsigned long exceptionCode = 0;
	std::optional<std::string> exceptionText;
	std::wstring reason;
	explicit operator bool() const { return failure == BringUpFailure::None; }
};

BringUpResult bringUpInstance(VSTPluginInstance& effect, const BringUpPlan& plan = {});
}
