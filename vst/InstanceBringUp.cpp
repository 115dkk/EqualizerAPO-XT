/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "InstanceBringUp.h"

namespace vst
{
namespace
{
void recordFault(BringUpResult& result, PluginCallResult fault)
{
	result.failure = fault.ending == PluginCallResult::Ending::StackOverflow
		? BringUpFailure::StackOverflow : BringUpFailure::StructuredException;
	result.exceptionCode = fault.exceptionCode;
}

template<class Call>
bool runStep(BringUpResult& result, BringUpStep step, const Call& call)
{
	result.step = step;
	try
	{
		bool accepted = false;
		const auto guarded = pluginSetupGuarded([&] { accepted = call(); });
		if (!guarded)
			recordFault(result, guarded);
		else if (!accepted)
			result.failure = BringUpFailure::Refused;
		else
			return true;
	}
	catch (const std::exception& error)
	{
		result.failure = BringUpFailure::CppException;
		result.exceptionText = error.what();
	}
	catch (...)
	{
		result.failure = BringUpFailure::CppException;
	}
	return false;
}

BringUpResult performSteps(VSTPluginInstance& effect, const BringUpPlan& plan)
{
	BringUpResult result;
	if (plan.initialize && !runStep(result, BringUpStep::Initialize, [&] { return effect.initialize(); }))
	{
		// The call can complete normally on this thread after the UI thread
		// contained a fault and detached the plug-in's interfaces.
		if (result.failure == BringUpFailure::Refused
			&& effect.initializationFailure() == VSTPluginInstance::InitializationFailure::StructuredException)
		{
			recordFault(result, effect.setupFault().result);
		}
		return result;
	}
	if (plan.negotiation)
	{
		VSTPluginInstance::NegotiationResult negotiated;
		if (!runStep(result, BringUpStep::Negotiate, [&] {
			negotiated = effect.negotiate(*plan.negotiation);
			return negotiated.accepted;
		}))
		{
			result.reason = std::move(negotiated.reason);
			if (result.failure == BringUpFailure::Refused && !effect.setupFault().result)
			{
				recordFault(result, effect.setupFault().result);
			}
			return result;
		}
	}
	if (!plan.processing)
		return result;

	const auto& setup = *plan.processing;
	result.prepared = runStep(result, BringUpStep::Prepare, [&] {
		return effect.prepareForProcessing(setup.sampleRate, setup.blockFrames, setup.width, setup.workspace);
	});
	if (!result.prepared)
	{
		if (!setup.allowUnprepared || result.failure != BringUpFailure::Refused)
			return result;
		result = {};
	}
	VSTPluginInstance::StateRestoreResult restored;
	if (setup.restore && !runStep(result, BringUpStep::Restore, [&] {
		restored = setup.restore(effect);
		return static_cast<bool>(restored);
	}))
	{
		if (result.failure != BringUpFailure::Refused || !setup.onRestoreRefused)
		{
			if (restored.reason)
				result.reason = restored.reason;
			return result;
		}
		setup.onRestoreRefused(restored.reason);
		result.failure = BringUpFailure::None;
	}
	if (setup.start)
		runStep(result, BringUpStep::Start, [&] { return effect.startProcessing(); });
	return result;
}
}

BringUpResult bringUpInstance(VSTPluginInstance& effect, const BringUpPlan& plan)
{
	auto result = performSteps(effect, plan);
	// audit #669 TD-90: even after start, a latency query enters the processor.
	if (result && plan.metadata)
	{
		runStep(result, BringUpStep::Metadata, [&] {
			*plan.metadata = {effect.numInputs(), effect.numOutputs(), effect.getInitialDelay()};
			return true;
		});
	}
	// audit #669 TD-90: every fault leaves an inert instance. A refusal
	// still owns its plug-in and follows normal teardown.
	if (!result && result.failure != BringUpFailure::Refused)
	{
		effect.detachAfterSetupFault();
		result.containedByInstance = true;
	}
	return result;
}
}
