/*
    This file is part of Equalizer APO, a system-wide equalizer.
    Copyright (C) 2026  115dkk

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

#include "stdafx.h"
#include "VST3Lifecycle.h"

using namespace std;
using namespace Steinberg;
using namespace Steinberg::Vst;

namespace
{
	// The plug-in is only called under the lock through here. With /EHsc a
	// structured exception unwinds past a lock_guard without unlocking it, and
	// the detach that follows takes the lock again. FaultActive.vst3 dies so in
	// testEngineFaultContainment (audit #467 TD-28), FaultPrepare.vst3 in
	// aPrepareFaultNeverCallsVst3TerminateOrRelease (audit #669 TD-90) and
	// FaultDeactivate.vst3 in aTeardownFaultLeavesTheEngineAndTheConfigurationUsable
	// (audit #711 TD-181).
	template<class Call>
	auto underSetupLock(std::mutex& mutex, const Call& call)
	{
		mutex.lock();
		__try
		{
			return call();
		}
		__finally
		{
			mutex.unlock();
		}
	}

	class TransitionGuard
	{
	public:
		explicit TransitionGuard(atomic<bool>& flag) : flag(flag)
		{
			bool expected = false;
			acquired = flag.compare_exchange_strong(expected, true, memory_order_acq_rel);
		}

		~TransitionGuard()
		{
			if (acquired)
				flag.store(false, memory_order_release);
		}

		explicit operator bool() const noexcept { return acquired; }

	private:
		atomic<bool>& flag;
		bool acquired = false;
	};

	// Whether setProcessing(true) put the processor in the Processing state.
	// kNotImplemented is the answer of the VST3 SDK's own AudioEffect base
	// class, so every plug-in that leaves setProcessing to it gives it and
	// processes normally; LoudMax VST3 1.47 is one, and taking the answer for a
	// refusal passed its audio through untouched (issue #478). Anything else
	// that is not kResultOk is a refusal.
	bool processingStarted(tresult result) noexcept
	{
		return result == kResultOk || result == kNotImplemented;
	}
}

void VST3Lifecycle::setInterfaces(IComponent* newComponent, IAudioProcessor* newProcessor)
{
	lock_guard<std::mutex> lock(mutex);
	component = newComponent;
	processor = newProcessor;
	prepared = false;
	active = false;
	processing.store(false, memory_order_release);
	editorSession = false;
	parameterFlushInProgress.store(false, memory_order_release);
}

void VST3Lifecycle::clearInterfaces()
{
	setInterfaces(nullptr, nullptr);
}

bool VST3Lifecycle::setupProcessing(const ProcessSetup& setup)
{
	TransitionGuard transition(parameterFlushInProgress);
	if (!transition)
		return false;

	return underSetupLock(mutex, [&] {
		if (processor == nullptr || active || editorSession || processing.load(memory_order_acquire))
			return false;
		ProcessSetup requested = setup;
		if (processor->setupProcessing(requested) != kResultOk)
			return false;
		prepared = true;
		return true;
	});
}

bool VST3Lifecycle::prepareOnce(int32 symbolicSampleSize)
{
	TransitionGuard transition(parameterFlushInProgress);
	if (!transition)
		return false;

	return underSetupLock(mutex, [&] {
		if (active || editorSession || processing.load(memory_order_acquire))
			return false;
		return prepareOnceLocked(symbolicSampleSize);
	});
}

bool VST3Lifecycle::prepareOnceLocked(int32 symbolicSampleSize)
{
	if (prepared)
		return true;
	if (processor == nullptr)
		return false;

	ProcessSetup setup;
	setup.processMode = kRealtime;
	setup.symbolicSampleSize = symbolicSampleSize;
	setup.maxSamplesPerBlock = 1;
	setup.sampleRate = 48000.0;
	if (processor->setupProcessing(setup) != kResultOk)
		return false;
	prepared = true;
	return true;
}

bool VST3Lifecycle::activate()
{
	TransitionGuard transition(parameterFlushInProgress);
	if (!transition)
		return false;

	return underSetupLock(mutex, [&] {
		if (editorSession || processing.load(memory_order_acquire))
			return false;
		return activateLocked();
	});
}

bool VST3Lifecycle::activateLocked()
{
	if (active)
		return true;
	if (component == nullptr || component->setActive(true) != kResultOk)
		return false;
	active = true;
	return true;
}

void VST3Lifecycle::deactivate()
{
	TransitionGuard transition(parameterFlushInProgress);
	if (!transition)
		return;

	underSetupLock(mutex, [&] {
		if (!editorSession && !processing.load(memory_order_acquire))
			deactivateLocked();
	});
}

void VST3Lifecycle::deactivateLocked()
{
	if (component != nullptr && active)
		component->setActive(false);
	active = false;
}

bool VST3Lifecycle::startProcessing()
{
	return underSetupLock(mutex, [&] {
		if (component == nullptr || processor == nullptr || processing.load(memory_order_acquire))
			return false;

		// Publish the transition before calling the plug-in. A synchronous
		// performEdit must leave its change queued instead of starting an idle flush.
		processing.store(true, memory_order_release);
		if (!activateLocked() || !processingStarted(processor->setProcessing(true)))
		{
			deactivateLocked();
			processing.store(false, memory_order_release);
			return false;
		}
		return true;
	});
}

void VST3Lifecycle::stopProcessing()
{
	underSetupLock(mutex, [&] {
		const bool wasProcessing = processing.load(memory_order_acquire);
		// Keep callbacks in queue-only mode through both plug-in calls.
		processing.store(true, memory_order_release);
		if (processor != nullptr && wasProcessing)
			processor->setProcessing(false);
		deactivateLocked();
		processing.store(false, memory_order_release);
	});
}

bool VST3Lifecycle::beginEditorSession(int32 symbolicSampleSize)
{
	TransitionGuard transition(parameterFlushInProgress);
	if (!transition)
		return false;

	return underSetupLock(mutex, [&] {
		if (component == nullptr || processor == nullptr || editorSession || active
			|| processing.load(memory_order_acquire))
		{
			return false;
		}
		if (!prepareOnceLocked(symbolicSampleSize) || !activateLocked())
			return false;
		if (!processingStarted(processor->setProcessing(true)))
		{
			deactivateLocked();
			return false;
		}
		editorSession = true;
		return true;
	});
}

void VST3Lifecycle::endEditorSession()
{
	TransitionGuard transition(parameterFlushInProgress);
	if (!transition)
		return;

	underSetupLock(mutex, [&] {
		if (!editorSession)
			return;
		editorSession = false;
		if (processor != nullptr)
			processor->setProcessing(false);
		deactivateLocked();
	});
}

bool VST3Lifecycle::flushParameters(ProcessData& data,
	const HasPendingChanges& hasPendingChanges,
	const PrepareParameterChanges& prepareParameterChanges,
	int32 symbolicSampleSize)
{
	if (component == nullptr || processor == nullptr
		|| processing.load(memory_order_acquire) || !hasPendingChanges())
	{
		return false;
	}

	TransitionGuard transition(parameterFlushInProgress);
	if (!transition)
		return false;

	return underSetupLock(mutex, [&] {
		if (processing.load(memory_order_acquire) || !hasPendingChanges())
			return false;

		// An editor session already holds the component in the Processing state.
		// Other idle instances use one activation cycle around the flush call.
		const bool sessionFlush = editorSession;
		bool activatedForFlush = false;
		if (!sessionFlush)
		{
			if (!active)
			{
				if (!prepareOnceLocked(symbolicSampleSize) || !activateLocked())
					return false;
				activatedForFlush = true;
			}
			if (!processingStarted(processor->setProcessing(true)))
			{
				if (activatedForFlush)
					deactivateLocked();
				return false;
			}
		}

		data.inputParameterChanges = prepareParameterChanges();
		processor->process(data);

		if (!sessionFlush)
		{
			processor->setProcessing(false);
			if (activatedForFlush)
				deactivateLocked();
		}
		return true;
	});
}

bool VST3Lifecycle::audioProcessing() const noexcept
{
	return processing.load(memory_order_acquire);
}

bool VST3Lifecycle::canProcessNow() const
{
	lock_guard<std::mutex> lock(mutex);
	return active && (editorSession || processing.load(memory_order_acquire));
}
