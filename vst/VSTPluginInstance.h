/*
    This file is part of Equalizer APO, a system-wide equalizer.
    Copyright (C) 2017  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "platform/windows/Win32Resource.h"
#include "FaultQuarantine.h"
#include "PluginCallGuard.h"
#include "VST3BusLayout.h"
#include "runtime/memory/AlignedMemory.h"

class VSTPluginLibrary;
class VSTPluginInstance;

struct VSTPluginInstanceDeleter
{
	void operator()(VSTPluginInstance* instance) const noexcept;
};
using VSTPluginInstancePtr = std::unique_ptr<VSTPluginInstance, VSTPluginInstanceDeleter>;

class VSTPluginInstance
{
public:
	enum class ProcessLevel { User = 1, Realtime = 2 };
	// Picks the format once. This header deliberately includes no VST SDK.
	// The key names the module and the saved state the instance stands for.
	// Outside tests and probes, vst::openInstance is the only caller.
	static VSTPluginInstancePtr create(const std::shared_ptr<VSTPluginLibrary>& library,
		VSTPluginInstance::ProcessLevel processLevel, vst::FaultKey key = {});
	// For a host whose saved state moves on while the instance lives.
	void setFaultKey(vst::FaultKey key) { faultKey = std::move(key); }
	bool isVST3() const;

	virtual ~VSTPluginInstance() = default;
	VSTPluginInstance(const VSTPluginInstance&) = delete;
	VSTPluginInstance& operator=(const VSTPluginInstance&) = delete;

	enum class InitializationFailure
	{
		Refused,
		StructuredException
	};
	bool initialize();
	// Drops every plug-in object without a call into the plug-in.
	void detach()
	{
		if (!isDetached)
		{
			isDetached = true;
			detachImpl();
		}
	}
	// The state is refused from now on, here and in every other host of this
	// process. A fault while processing goes through detach() alone: the user
	// can choose to have those retried.
	void detachAfterSetupFault()
	{
		faultKey.record();
		detach();
	}
	bool detached() const noexcept { return isDetached; }
	const PluginSetupFault& setupFault() const { return lastSetupFault; }
	virtual InitializationFailure initializationFailure() const {return InitializationFailure::Refused;}

	virtual int numInputs() const = 0;
	virtual int numOutputs() const = 0;
private:
	// Proposes a bus layout matching channelCount to the plugin (VST3 only;
	// VST2 channel counts are fixed by the effect). Returns true when the
	// plugin afterwards spans at least channelCount channels, so a single
	// instance can process the whole device width. numInputs()/numOutputs()
	// reflect the negotiated result either way.
	virtual bool negotiateChannelCount(int channelCount,
		const std::vector<std::wstring>& channelNames) = 0;
protected:
	// Proposes different input and output widths - a stereo input bus feeding
	// a full-width output bus, the DAW-style layout upmixer plugins key their
	// engine on. Returns true only when the plugin accepts both widths
	// exactly; on rejection the plugin's own preferred layout is re-applied.
	virtual bool negotiateBusChannelCounts(int inputChannelCount, int outputChannelCount,
		const std::vector<std::wstring>& inputChannelNames,
		const std::vector<std::wstring>& outputChannelNames) = 0;
	// Negotiates the logical contract used by VSTPlugin Input/Output. Explicit directions
	// accept only arrangements belonging to that layout; Auto directions retain
	// the existing device-width negotiation and may use the plug-in's current
	// arrangement. No preferred-layout fallback is applied after a failure.
	virtual bool negotiateBusLayouts(VST3BusLayout inputLayout, VST3BusLayout outputLayout,
		int automaticChannelCount, const std::vector<std::wstring>& inputChannelNames,
		const std::vector<std::wstring>& outputChannelNames) = 0;
public:
	// Logical names for the VST3 arrangements most recently reported by the
	// processor. Unknown or vendor-specific arrangements intentionally remain
	// empty so diagnostics never claim a layout from channel count alone.
	virtual std::optional<VST3BusLayout> getNegotiatedVST3InputLayout() const = 0;
	virtual std::optional<VST3BusLayout> getNegotiatedVST3OutputLayout() const = 0;
	// The main buses as the plug-in set them up by itself, before the host
	// proposed anything. Zero where the format has no such default (VST2).
	virtual VST3BusWidths defaultBusWidths() const { return {}; }
	virtual bool canProcessNow() const = 0;
	virtual int uniqueID() const = 0;
	virtual std::wstring getName() const = 0;
	virtual int getInitialDelay() const = 0;

	struct NegotiationRequest
	{
		std::optional<VST3BusContract> contract;
		int channelCount = 2;
		std::vector<std::wstring> channelNames;
		bool stereoInput = false;
	};
	struct NegotiationResult
	{
		enum class Path { Automatic, Preferred, StereoInput, Contract };
		bool accepted = false;
		int inputs = 0;
		int outputs = 0;
		std::optional<VST3BusLayout> inputLayout;
		std::optional<VST3BusLayout> outputLayout;
		Path path = Path::Automatic;
		std::wstring reason;
	};
	NegotiationResult negotiate(const NegotiationRequest& request);

	// Serial split instances share one workspace, as the engine did before
	// moving conversion here. Concurrent instances must not share it.
	struct ProcessingWorkspace
	{
		std::vector<float*> floatInputs, floatOutputs;
		AlignedMemory::UniqueAllocation<float> floatInputBuffer, floatOutputBuffer;
		std::vector<double*> doubleInputs, doubleOutputs;
		AlignedMemory::UniqueAllocation<double> doubleInputBuffer, doubleOutputBuffer;
		int inputs = 0, outputs = 0, frames = 0;
	};
	enum class InputWidth { Double, Float };
	bool prepareForProcessing(float sampleRate, int blockSize,
		InputWidth width = InputWidth::Double,
		const std::shared_ptr<ProcessingWorkspace>& sharedWorkspace = nullptr);
	bool processBlock(double** input, double** output, unsigned frames);
	bool processBlock(float** input, float** output, unsigned frames);

	class ProcessingLease
	{
	public:
		ProcessingLease() = default;
		~ProcessingLease() { reset(); }
		ProcessingLease(const ProcessingLease&) = delete;
		ProcessingLease& operator=(const ProcessingLease&) = delete;
		bool acquire(VSTPluginInstance* instance);
		void reset();
	private:
		VSTPluginInstance* owner = nullptr;
	};
	struct StateRestoreResult
	{
		const wchar_t* reason = nullptr;
		explicit operator bool() const { return reason == nullptr; }
	};
	virtual StateRestoreResult writeToEffect(const std::wstring& chunkData,
		const std::unordered_map<std::wstring, float>& paramMap) = 0;
	// audit #669 TD-90: a live plug-in can return an empty state. A failed
	// read must never replace a caller's previously saved settings.
	[[nodiscard]] virtual bool readFromEffect(std::wstring& chunkData,
		std::unordered_map<std::wstring, float>& paramMap) const = 0;

	struct ParameterInfo
	{
		uint32_t id = 0;
		std::wstring name;
		std::wstring unit;
		std::wstring display;
		double value = 0.0;
		bool writable = false;
		bool readOnly = false;
		bool hidden = false;
	};
	virtual bool listParameters(std::vector<ParameterInfo>&) const { return false; }
	virtual bool setParameter(uint32_t, double, double&, std::wstring&) { return false; }

	using WritableParameterValues = std::vector<std::pair<uint32_t, double>>;
	// VST3-only semantic state used by the Editor to set aside volatile raw
	// state and read-only meters. VST2 keeps its existing chunk comparison.
	virtual bool readWritableParameterValues(WritableParameterValues& values) const
	{
		values.clear();
		return false;
	}
	virtual uint64_t parameterEditSequence() const { return 0; }

	virtual bool startProcessing() = 0;
private:
	virtual void processDoubleReplacing(double** inputArray, double** outputArray, int frameCount) = 0;
	virtual void processReplacing(float** inputArray, float** outputArray, int frameCount) = 0;
	virtual void process(float** inputArray, float** outputArray, int frameCount) = 0;
public:
	virtual void stopProcessing() = 0;
	// These leave the plug-in, or a part of it. False when it died in the call
	// or earlier: the fault is recorded under the key, the instance is detached
	// and nothing calls the plug-in again. The caller has nothing left to do.
	bool stopProcessingSafely()
	{
		return leavePlugin(L"stopProcessing", [&] { stopProcessing(); });
	}
	bool stopEditingSafely()
	{
		return leavePlugin(L"stopEditing", [&] { stopEditing(); });
	}
	// Closes the editor and hands every plug-in object back. The destructor does
	// the same; a caller that needs the outcome calls it first.
	virtual bool releasePlugin() { return true; }

	bool startEditing(HWND hWnd, short* width, short* height, double scaleFactor = 1.0);
	// Re-scales an open editor after its host frame moves to a display
	// with another device pixel ratio. Returns false when no editor is open.
	bool setEditorScale(double scaleFactor);
	virtual void doIdle() = 0;
	virtual void stopEditing() = 0;
	// A size request from the plug-in's editor, in the units its format uses.
	virtual void onSizeWindow(int w, int h) = 0;

private:
	// The sample widths the plug-in takes, recorded by the implementation
	// when it loads (and, for VST2, refreshed before processing starts).
	bool canReplacing() const { return floatProcessing; }
	bool canDoubleReplacing() const { return doubleProcessing; }
public:
	// EAPO slot -> plug-in bus slot. Empty for VST2, which keeps the
	// identity order.
	const std::vector<int>& getVST3InputChannelMapping() const { return inputMapping; }
	const std::vector<int>& getVST3OutputChannelMapping() const { return outputMapping; }

	int getUsedChannelCount() const { return usedChannelCount; }
	void setUsedChannelCount(int count) { usedChannelCount = count; }
	float getSampleRate() const { return sampleRate; }
	ProcessLevel getProcessLevel() const { return processLevel; }
	int getLanguage() const { return language; }
	void setLanguage(int value) { language = value; }

	void setAutomateFunc(std::function<void()> func) { automateFunc = std::move(func); }
	void onAutomate()
	{
		if (automateFunc)
			automateFunc();
	}
	void setSizeWindowFunc(std::function<void(int, int)> func) { sizeWindowFunc = std::move(func); }

protected:
	PluginSetupFault lastSetupFault{};
	virtual void detachImpl() {}
	virtual bool initializeImpl() = 0;
	virtual bool prepareProcessingImpl(float sampleRate, int blockSize) = 0;
	// Derived destructors call this before releasing any plug-in object; the
	// base destructor would be too late to suppress teardown callbacks.
	void clearCallbacks() noexcept
	{
		automateFunc = nullptr;
		sizeWindowFunc = nullptr;
	}
	// Every call that leaves the plug-in, or a part of it, is made in here.
	// audit #711 TD-181: FaultDeactivate.vst3 and FaultTerminate.vst3 die on the
	// way out, and audiodg must outlive them
	// (aTeardownFaultLeavesTheEngineAndTheConfigurationUsable).
	template<class Call>
	bool leavePlugin(const wchar_t* step, const Call& call)
	{
		if (detached() || detachBesideDead())
			return false;
		const PluginCallResult result = pluginCallGuarded(call);
		if (!result)
			abandonPlugin(step, result);
		return static_cast<bool>(result);
	}
	// Gives the windows an abandoned editor left under its parent the system's
	// window procedure: their timers and paint messages keep arriving until the
	// parent goes.
	static void silenceEditorWindows(HWND parent);
	static constexpr int defaultEditorWidth = 400;
	static constexpr int defaultEditorHeight = 300;
	static short logicalEditorSize(int physical, double scaleFactor);
	virtual bool startEditingImpl(HWND hWnd, short* width, short* height, double scaleFactor) = 0;
	virtual bool rescaleEditorImpl(double scaleFactor) = 0;

	VSTPluginInstance(const std::shared_ptr<VSTPluginLibrary>& library, VSTPluginInstance::ProcessLevel processLevel)
		: library(library), processLevel(processLevel)
	{
	}

	// Hands a logical editor size to the Qt frame that hosts the editor.
	void notifySizeWindow(int w, int h)
	{
		if (sizeWindowFunc)
			sizeWindowFunc(w, h);
	}

	std::shared_ptr<VSTPluginLibrary> library;
	float sampleRate = 0.0f;
	int usedChannelCount = -1;
	bool floatProcessing = true;
	bool doubleProcessing = false;
	std::vector<int> inputMapping;
	std::vector<int> outputMapping;
	std::function<void()> automateFunc;
	std::function<void(int, int)> sizeWindowFunc;

private:
	// Another instance of this module and state died on its way out: this one
	// would take the same way, so it stays behind as well. A fault while
	// processing says nothing about that way.
	bool detachBesideDead();
	void abandonPlugin(const wchar_t* step, const PluginCallResult& fault);

	vst::FaultKey faultKey;
	bool isDetached = false;
	bool metadataValid() const;
	std::shared_ptr<ProcessingWorkspace> workspace;
	int processingInputs = 0;
	int processingOutputs = 0;
	unsigned processingFrames = 0;
	ProcessLevel processLevel = ProcessLevel::User;
	int language = 1;
};
