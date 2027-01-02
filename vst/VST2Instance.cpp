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

// VST2 hosting behind VSTPluginInstance (audit #348 C4/TD-40): the AEffect,
// its host callback (the audioMaster), and every VST2 operation of an
// instance - loading with its __try/__except guard, processing, the editor
// and chunk/parameter state.

#include "stdafx.h"
#include <array>
#include <atomic>
#include "../Version.h"
#include "PluginCallGuard.h"
#include "text/WideString.h"
#include "platform/windows/TextEncoding.h"
#include "services/logging/Logging.h"
#include "aeffectx.h"
#include "VSTPluginLibrary.h"
#include "VSTPluginInstance.h"
#include "VSTChunkBase64.h"
#include "VSTBoundedString.h"

using namespace std;
using vstchunk::decodeBase64;
using vstchunk::encodeBase64;

#define equalizerApoVSTID VST_FOURCC('E', 'A', 'P', 'O');

namespace
{
#ifdef _DEBUG
// The audioMaster can run on any plug-in thread. Copy bounded records without
// waiting or allocating; control-thread calls drain them through Logging.
class CallbackLog
{
public:
	void enqueue(vst_effect_t* effect, int32_t opcode, int32_t index, int64_t value, const char* ptr, float opt)
	{
		if (busy.test_and_set(std::memory_order_acquire))
			return;
		if (count < records.size())
		{
			Record& record = records[count++];
			record = {};
			record.effect = effect;
			record.opcode = opcode;
			record.index = index;
			record.value = value;
			record.ptr = ptr;
			record.opt = opt;
			record.host = effect != nullptr ? effect->host_internal : nullptr;
			if (opcode == VST_HOST_OPCODE_SUPPORTS && ptr != nullptr)
			{
				for (size_t i = 0; i + 1 < record.canDo.size() && ptr[i] != '\0'; i++)
					record.canDo[i] = ptr[i];
			}
		}
		busy.clear(std::memory_order_release);
	}

	void drain()
	{
		std::array<Record, capacity> pending;
		if (busy.test_and_set(std::memory_order_acquire))
			return;
		const size_t pendingCount = count;
		for (size_t i = 0; i < pendingCount; i++)
			pending[i] = records[i];
		count = 0;
		busy.clear(std::memory_order_release);
		for (size_t i = 0; i < pendingCount; i++)
		{
			const Record& record = pending[i];
			TraceFStatic(L"vst: %p opcode: %d index: %d value: %lld ptr: %p opt: %f host_internal: %p",
				record.effect, record.opcode, record.index, static_cast<long long>(record.value), record.ptr, record.opt, record.host);
			if (record.opcode == VST_HOST_OPCODE_SUPPORTS)
				TraceFStatic(L"VST canDo: %hs", record.canDo.data());
		}
	}

private:
	struct Record
	{
		vst_effect_t* effect = nullptr;
		int32_t opcode = 0;
		int32_t index = 0;
		int64_t value = 0;
		const char* ptr = nullptr;
		float opt = 0.0f;
		void* host = nullptr;
		std::array<char, 64> canDo{};
	};
	static constexpr size_t capacity = 32;
	std::atomic_flag busy = ATOMIC_FLAG_INIT;
	std::array<Record, capacity> records{};
	size_t count = 0;
};

CallbackLog callbackLog;
#endif

struct VST2EffectDeleter
{
	void operator()(vst_effect_t* effect) const noexcept
	{
		if (effect != NULL)
		{
			// A broken plugin must not take down the host while its RAII owner
			// unwinds. The plugin's memory is no longer safely reclaimable here.
			// A caught overflow consumes the thread's guard page; re-arm it after SEH unwinds.
			pluginCallGuarded([&] {
				effect->control(effect, VST_EFFECT_OPCODE_DESTROY, 0, 0, NULL, 0.0f);
			});
		}
	}
};

using VST2EffectPtr = std::unique_ptr<vst_effect_t, VST2EffectDeleter>;

class VST2Instance final : public VSTPluginInstance
{
public:
	VST2Instance(const std::shared_ptr<VSTPluginLibrary>& library, VSTPluginInstance::ProcessLevel processLevel)
		: VSTPluginInstance(library, processLevel)
	{
	}

	~VST2Instance() override
	{
		releasePlugin();
#ifdef _DEBUG
		callbackLog.drain();
#endif
	}

	bool releasePlugin() override
	{
		// The effect may still call back while it is destroyed; nothing it
		// reaches through the callback may run a caller's closure any more.
		clearCallbacks();
		if (!leavePlugin(L"close", [&] {
			if (effect)
				effect->control(effect.get(), VST_EFFECT_OPCODE_DESTROY, 0, 0, NULL, 0.0f);
		}))
			return false;
		static_cast<void>(effect.release());
		return true;
	}

protected:
	bool initializeImpl() override;
	void detachImpl() override
	{
		clearCallbacks();
		vst2Processing = false;
		silenceEditorWindows(editorWindow);
		editorWindow = nullptr;
		// audit #669 TD-90: abandon the effect without dispatching close.
		// Even its host pointer belongs to possibly damaged plug-in memory,
		// and after a fault in close that memory may have another owner.
		if (auto* abandoned = effect.release())
		{
			pluginCallGuarded([&] {
				if (abandoned->host_internal == this)
					abandoned->host_internal = nullptr;
			});
		}
	}
public:
	InitializationFailure initializationFailure() const override {return lastInitializationFailure;}

	int numInputs() const override
	{
		if (effect == NULL)
			return 0;

		return effect->num_inputs;
	}

	int numOutputs() const override
	{
		if (effect == NULL)
			return 0;

		return effect->num_outputs;
	}

	// VST2 channel counts are fixed by the effect; negotiation only checks
	// whether they are wide enough.
	bool negotiateChannelCount(int channelCount, const vector<wstring>&) override
	{
		return max(numInputs(), numOutputs()) >= channelCount;
	}

	bool negotiateBusChannelCounts(int inputChannelCount, int outputChannelCount,
		const vector<wstring>&, const vector<wstring>&) override
	{
		return numInputs() >= inputChannelCount && numOutputs() >= outputChannelCount;
	}

	// Bus layouts are a VST3 contract.
	bool negotiateBusLayouts(VST3BusLayout, VST3BusLayout, int,
		const vector<wstring>&, const vector<wstring>&) override
	{
		return false;
	}

	optional<VST3BusLayout> getNegotiatedVST3InputLayout() const override { return nullopt; }
	optional<VST3BusLayout> getNegotiatedVST3OutputLayout() const override { return nullopt; }

	bool canProcessNow() const override { return vst2Processing; }

	int uniqueID() const override
	{
		if (effect == NULL)
			return 0;

		return effect->unique_id;
	}

	wstring getName() const override
	{
		if (effect == NULL)
			return L"";

		char buf[256] = {};
		effect->control(effect.get(), VST_EFFECT_OPCODE_EFFECT_NAME, 0, 0, buf, 0.0f);
		buf[255] = '\0'; // just to be sure

		return wintext::toWideString(vsttext::boundedString(buf), CP_UTF8);
	}

	int getInitialDelay() const override
	{
		if (effect == NULL)
			return 0;

		return effect->delay;
	}

	bool prepareProcessingImpl(float sampleRate, int blockSize) override
	{
		if (effect == NULL)
			return false;

		this->sampleRate = sampleRate;
		effect->control(effect.get(), VST_EFFECT_OPCODE_SET_SAMPLE_RATE, 0, 0, NULL, sampleRate);
		effect->control(effect.get(), VST_EFFECT_OPCODE_SET_BLOCK_SIZE, 0, blockSize, NULL, 0.0f);
		refreshSampleWidths();
		return true;
	}

	StateRestoreResult writeToEffect(const wstring& chunkData, const unordered_map<wstring, float>& paramMap) override;
	bool readFromEffect(wstring& chunkData, unordered_map<wstring, float>& paramMap) const override;
	bool listParameters(vector<ParameterInfo>& out) const override;
	bool setParameter(uint32_t id, double normalized, double& actual, wstring& display) override;

	bool startProcessing() override
	{
		if (effect == NULL)
			return false;

		effect->control(effect.get(), VST_EFFECT_OPCODE_SUSPEND, 0, 1, NULL, 0.0f);
		effect->control(effect.get(), VST_EFFECT_OPCODE_PROCESS_BEGIN, 0, 0, NULL, 0.0f);
		refreshSampleWidths();
		vst2Processing = true;
		return true;
	}

	void processDoubleReplacing(double** inputArray, double** outputArray, int frameCount) override
	{
		if (effect == NULL)
			return;

		effect->process_double(effect.get(), inputArray, outputArray, frameCount);
	}

	void processReplacing(float** inputArray, float** outputArray, int frameCount) override
	{
		if (effect == NULL)
			return;

		effect->process_float(effect.get(), inputArray, outputArray, frameCount);
	}

	void process(float** inputArray, float** outputArray, int frameCount) override
	{
		if (effect == NULL)
			return;

		effect->process(effect.get(), inputArray, outputArray, frameCount);
	}

	void stopProcessing() override
	{
		if (effect == NULL)
			return;

		effect->control(effect.get(), VST_EFFECT_OPCODE_PROCESS_END, 0, 0, NULL, 0.0f);
		effect->control(effect.get(), VST_EFFECT_OPCODE_SUSPEND, 0, 0, NULL, 0.0f);
		vst2Processing = false;
#ifdef _DEBUG
		callbackLog.drain();
#endif
	}

	bool startEditingImpl(HWND hWnd, short* width, short* height, double scaleFactor) override;
	bool rescaleEditorImpl(double scaleFactor) override;

	void doIdle() override
	{
		if (effect == NULL)
			return;

		effect->control(effect.get(), VST_EFFECT_OPCODE_EDITOR_KEEP_ALIVE, 0, 0, NULL, 0.0f);
#ifdef _DEBUG
		callbackLog.drain();
#endif
	}

	void stopEditing() override
	{
		editorOpen = false;
		if (effect == NULL)
			return;

		effect->control(effect.get(), VST_EFFECT_OPCODE_EDITOR_CLOSE, 0, 0, NULL, 0.0f);
		editorWindow = nullptr;
	}

	// VST2 editor resize requests use the parent window's physical pixels.
	void onSizeWindow(int w, int h) override
	{
		notifySizeWindow(logicalEditorSize(w, editorScaleFactor),
			logicalEditorSize(h, editorScaleFactor));
	}

	// Backing store for VST_HOST_OPCODE_GET_TIME, refreshed and returned per
	// call. Per instance: plugins in different audio streams process
	// concurrently, so a shared global here would let them race on one struct.
	vst_time_info* hostTimeInfo()
	{
		vstTime.sampleRate = getSampleRate();
		return &vstTime;
	}

private:
	// Audit #250 F040: the VST2 loader distinguishes its failure modes so
	// initialize() can log the actual reason (the old bool collapsed every
	// failure into "an exception").
	enum class LoadResult
	{
		Loaded,
		Crashed,
		NoEntryPoint,
		WrongMagicNumber
	};

	InitializationFailure lastInitializationFailure = InitializationFailure::Refused;
	LoadResult load();
	void requestContentScale(double scale)
	{
		effect->control(effect.get(), VST_EFFECT_OPCODE_CUSTOM,
			VST_EFFECT_CONTENT_SCALE_INDEX, VST_EFFECT_CONTENT_SCALE_VALUE,
			NULL, static_cast<float>(scale));
	}

	// The engine asks for the sample width before every block. The effect's
	// flags are read here instead, on the control thread (after loading and
	// again before processing starts), so that query is a plain member read.
	void refreshSampleWidths()
	{
		// Without an effect the accessors have always answered float yes,
		// double no.
		floatProcessing = effect == NULL || (effect->flags & VST_EFFECT_FLAG_SUPPORTS_FLOAT) != 0;
		doubleProcessing = effect != NULL && (effect->flags & VST_EFFECT_FLAG_SUPPORTS_DOUBLE) != 0;
	}

	VST2EffectPtr effect;
	bool vst2Processing = false;
	double editorScaleFactor = 1.0;
	bool editorScaleSupported = false;
	bool editorOpen = false;
	// The caller's window the effect was given; set while it may have children there.
	HWND editorWindow = nullptr;
	vst_time_info vstTime{ 0,0,0,0,0,0,0,0,0,0,{0}, 0xFFFF };
};

intptr_t callback(struct vst_effect_t* effect, int32_t opcode, int32_t index, int64_t value, const char* ptr, float opt)
{
	VST2Instance* instance = effect != NULL ? (VST2Instance*)effect->host_internal : NULL;
#ifdef _DEBUG
	callbackLog.enqueue(effect, opcode, index, value, ptr, opt);
#endif

	switch (opcode)
	{
	case VST_HOST_OPCODE_VST_VERSION:
		return VST_VERSION_2_4_0_0;

	case VST_HOST_OPCODE_CURRENT_EFFECT_ID:
		return equalizerApoVSTID;

	// Audit #250 F027: these two cases used to be spelled with the effect
	// constants (0x30/0x31). In the host callback 0x31 is
	// VST_HOST_OPCODE_GET_INPUT_SPEAKER_ARRANGEMENT, whose contract returns
	// a pointer - answering it with a version integer invited plugins to
	// dereference it inside audiodg. The host product/vendor queries are
	// 0x21/0x22.
	case VST_HOST_OPCODE_PRODUCT_NAME:
		if (ptr == nullptr)
			return 0;
		strcpy_s((char*) ptr, 64, "Equalizer APO");
		return 1;

	case VST_HOST_OPCODE_VENDOR_VERSION:
		// The low byte (a fourth version component) is always zero.
		return (intptr_t) (MAJOR << 24 | MINOR << 16 | REVISION << 8);

	case VST_HOST_OPCODE_GET_INPUT_SPEAKER_ARRANGEMENT:
		// Pointer contract; we do not provide an arrangement. Returning 0
		// (null) is the documented "not supported" answer.
		return 0;

	case VST_HOST_OPCODE_PIN_CONNECTED:
		if (instance != NULL)
			return index < instance->getUsedChannelCount() ? 0 : 1;
		else
			return 0;

	case VST_HOST_OPCODE_IO_MODIFIED:
		// The host reads the I/O layout only while loading the plug-in.
		return 0;

	case VST_HOST_OPCODE_IO_NEED_IDLE:
		// The host does not promise periodic idle calls.
		return 0;

	case VST_HOST_OPCODE_EDITOR_UPDATE:
		return instance != NULL ? effect->control(effect, VST_EFFECT_OPCODE_EDITOR_KEEP_ALIVE, 0, 0, NULL, 0.0f) : 0;

	case VST_HOST_OPCODE_GET_TIME:
		if (instance != NULL)
			return (intptr_t)instance->hostTimeInfo();
		return 0;

	case VST_HOST_OPCODE_GET_SAMPLE_RATE:
		if (instance != NULL)
			return (intptr_t)instance->getSampleRate();
		return 0;

	case VST_HOST_OPCODE_GET_ACTIVE_THREAD:
		if (instance != NULL)
			return static_cast<int>(instance->getProcessLevel());
		return 0;

	case VST_HOST_OPCODE_LANGUAGE:
		if (instance != NULL)
			return instance->getLanguage();
		return 0;

	case VST_HOST_OPCODE_GET_REPLACE_OR_ACCUMULATE:
		return 1;

	case VST_HOST_OPCODE_EDITOR_RESIZE:
		if (instance != NULL && index > 0 && value > 0)
		{
			instance->onSizeWindow((int)index, (int)value);
			return 1;
		}
		return 0;

	case VST_HOST_OPCODE_SUPPORTS:
		{
			const char* s = (const char*)ptr;
			if (s == nullptr)
				return 0;
			if (strcmp(s, "startStopProcess") == 0 ||
				strcmp(s, "sizeWindow") == 0)
				return 1;
		}
		return 0;

	case VST_HOST_OPCODE_AUTOMATE:
		if (instance != NULL)
			instance->onAutomate();
		return 0;

	case VST_HOST_OPCODE_PARAM_START_EDIT:
	case VST_HOST_OPCODE_PARAM_STOP_EDIT:
	case VST_HOST_OPCODE_KEEPALIVE_OR_IDLE:
	case VST_HOST_OPCODE_WANT_MIDI:
		return 0;
	}

	return 0;
}

VST2Instance::LoadResult VST2Instance::load()
{
	LoadResult result = LoadResult::Loaded;
	// A caught overflow consumes the thread's guard page; re-arm it after SEH unwinds.
	const auto guarded = pluginCallGuarded([&] {
		vst_effect_t* candidate = library->VSTPluginMain(callback);
		if (candidate == NULL)
		{
			result = LoadResult::NoEntryPoint;
		}
		else if (candidate->magic_number != VST_MAGICNUMBER)
		{
			result = LoadResult::WrongMagicNumber;
		}
		else
		{
			effect.reset(candidate);
			effect->host_internal = this;
			effect->control(effect.get(), VST_EFFECT_OPCODE_INITIALIZE, 0, 0, NULL, 0.0f);

			usedChannelCount = max(numInputs(), numOutputs());
			refreshSampleWidths();
		}
	});
	if (!guarded)
	{
		lastSetupFault = {L"initialize", guarded};
		result = LoadResult::Crashed;
	}

	return result;
}

bool VST2Instance::initializeImpl()
{
	lastInitializationFailure = InitializationFailure::Refused;
	// load() must stay free of objects requiring stack unwinding because it
	// uses a __try/__except guard (MSVC C2712), so log its failure reasons here where
	// constructing the std::wstring temporary from getLibPath is allowed.
	// Audit #250 F040: the loader now reports which of its three failure
	// modes happened instead of blaming every one on "an exception".
	const LoadResult result = load();
#ifdef _DEBUG
	callbackLog.drain();
#endif
	switch (result)
	{
	case LoadResult::Loaded:
		return true;
	case LoadResult::Crashed:
		lastInitializationFailure = InitializationFailure::StructuredException;
		LogF(L"VST2 plugin %s raised a structured exception during initialization.", library->getLibPath().c_str());
		return false;
	case LoadResult::NoEntryPoint:
		LogF(L"VST2 plugin %s returned no effect from its entry point, not loading it.", library->getLibPath().c_str());
		return false;
	case LoadResult::WrongMagicNumber:
	default:
		LogF(L"VST2 plugin %s has wrong magic number, not loading it.", library->getLibPath().c_str());
		return false;
	}
}

bool VST2Instance::startEditingImpl(HWND hWnd, short* width, short* height, double scaleFactor)
{
	if (effect == NULL)
		return false;

	// An effect without its own editor has nothing to open; asking anyway
	// left rect uninitialised and dereferenced it (audit #348 TD-14).
	if ((effect->flags & VST_EFFECT_FLAG_EDITOR) == 0)
		return false;

	editorOpen = false;
	editorScaleFactor = scaleFactor;
	editorScaleSupported = effect->control(effect.get(), VST_EFFECT_OPCODE_SUPPORTS,
		0, 0, (void*)vst_effect_supports.supportsViewDpiScaling, 0.0f) == 1;
	if (editorScaleSupported)
		requestContentScale(scaleFactor);

	vst_rect_t* rect = nullptr;
	effect->control(effect.get(), VST_EFFECT_OPCODE_EDITOR_GET_RECT, 0, 0, &rect, 0.0f);
	editorWindow = hWnd;
	effect->control(effect.get(), VST_EFFECT_OPCODE_EDITOR_OPEN, 0, 0, hWnd, 0.0f);
	// JUCE 6.0.0 to 6.1.2 drop a scale received before the editor exists;
	// repeat it now that the editor is open.
	if (editorScaleSupported)
		requestContentScale(scaleFactor);
	effect->control(effect.get(), VST_EFFECT_OPCODE_EDITOR_GET_RECT, 0, 0, &rect, 0.0f);

	if (rect == nullptr || rect->right - rect->left <= 0 || rect->bottom - rect->top <= 0)
	{
		// Opened but unsized: close it again, since a false return means the
		// caller will not call stopEditing() for this window.
		effect->control(effect.get(), VST_EFFECT_OPCODE_EDITOR_CLOSE, 0, 0, NULL, 0.0f);
		editorWindow = nullptr;
		return false;
	}

	if (width != NULL)
		*width = logicalEditorSize(rect->right - rect->left, scaleFactor);
	if (height != NULL)
		*height = logicalEditorSize(rect->bottom - rect->top, scaleFactor);
	editorOpen = true;
	return true;
}

bool VST2Instance::rescaleEditorImpl(double scaleFactor)
{
	if (effect == NULL || !editorOpen)
		return false;

	editorScaleFactor = scaleFactor;
	if (editorScaleSupported)
		requestContentScale(scaleFactor);

	vst_rect_t* rect = nullptr;
	effect->control(effect.get(), VST_EFFECT_OPCODE_EDITOR_GET_RECT, 0, 0, &rect, 0.0f);
	if (rect != nullptr && rect->right - rect->left > 0 && rect->bottom - rect->top > 0)
	{
		notifySizeWindow(logicalEditorSize(rect->right - rect->left, scaleFactor),
			logicalEditorSize(rect->bottom - rect->top, scaleFactor));
	}
	return true;
}

VSTPluginInstance::StateRestoreResult VST2Instance::writeToEffect(const wstring& chunkData, const unordered_map<wstring, float>& paramMap)
{
	if (effect == NULL)
		return {L"The plug-in instance is unavailable"};

	if (effect->flags & VST_EFFECT_FLAG_CHUNKS)
	{
		if (chunkData != L"")
		{
			vector<char> data;
			// testStateRestoreFailureIsReported truncates a saved chunk; silently
			// skipping it runs factory defaults without a diagnostic (audit #467 TD-36).
			if (!decodeBase64(chunkData, data) || data.empty())
				return {L"ChunkData is not valid base64 state"};
			// VST2 has no portable success indication for effSetChunk: JUCE's
			// handleSetData restores state and returns zero. testZeroStateResult
			// reproduces that behavior; zero must not become a false refusal.
			effect->control(effect.get(), VST_EFFECT_OPCODE_SET_CHUNK_DATA, 1, data.size(), data.data(), 0.0f);
		}
	}
	else
	{
		for (int i = 0; i < effect->num_params; i++)
		{
			// The plug-in may leave this untouched: testForeignParameterNames
			// reproduces a stale previous name (audit #467 TD-52).
			char buf[256] = {};
			effect->control(effect.get(), VST_EFFECT_OPCODE_PARAM_GET_NAME, i, 0, buf, 0.0f);
			buf[255] = '\0'; // just to be sure
			wstring name = wintext::toWideString(vsttext::boundedString(buf), CP_UTF8);
			auto it = paramMap.find(name);
			if (it != paramMap.end())
				effect->set_parameter(effect.get(), i, it->second);
		}
	}
	return {};
}

bool VST2Instance::readFromEffect(wstring& chunkData, unordered_map<wstring, float>& paramMap) const
{
	if (detached() || effect == NULL)
		return false;

	chunkData = L"";
	paramMap.clear();

	if (effect->flags & VST_EFFECT_FLAG_CHUNKS)
	{
		BYTE* chunk = NULL;
		int size = (int)effect->control(effect.get(), VST_EFFECT_OPCODE_GET_CHUNK_DATA, 1, 0, &chunk, 0.0f);
		if (chunk != NULL && size > 0)
			encodeBase64(chunk, static_cast<size_t>(size), chunkData);
	}
	else
	{
		for (int i = 0; i < effect->num_params; i++)
		{
			// The plug-in may leave this untouched: testForeignParameterNames
			// reproduces a stale previous name (audit #467 TD-52).
			char buf[256] = {};
			effect->control(effect.get(), VST_EFFECT_OPCODE_PARAM_GET_NAME, i, 0, buf, 0.0f);
			buf[255] = '\0'; // just to be sure
			float value = effect->get_parameter(effect.get(), i);
			paramMap[wintext::toWideString(vsttext::boundedString(buf), CP_UTF8)] = value;
		}
	}
	return true;
}

bool VST2Instance::listParameters(vector<ParameterInfo>& out) const
{
	out.clear();
	if (effect == NULL || effect->num_params < 0 || effect->num_params > 1000000
		|| effect->get_parameter == NULL || effect->set_parameter == NULL)
		return false;

	out.reserve(static_cast<size_t>(effect->num_params));
	for (int index = 0; index < effect->num_params; ++index)
	{
		char name[256] = {};
		char unit[256] = {};
		char display[256] = {};
		effect->control(effect.get(), VST_EFFECT_OPCODE_PARAM_GET_NAME, index, 0, name, 0.0f);
		effect->control(effect.get(), VST_EFFECT_OPCODE_PARAM_GET_LABEL, index, 0, unit, 0.0f);
		effect->control(effect.get(), VST_EFFECT_OPCODE_PARAM_GET_VALUE, index, 0, display, 0.0f);
		name[255] = '\0';
		unit[255] = '\0';
		display[255] = '\0';

		ParameterInfo info;
		info.id = static_cast<uint32_t>(index);
		info.name = wintext::toWideString(vsttext::boundedString(name), CP_UTF8);
		info.unit = wintext::toWideString(vsttext::boundedString(unit), CP_UTF8);
		info.display = wintext::toWideString(vsttext::boundedString(display), CP_UTF8);
		info.value = effect->get_parameter(effect.get(), index);
		info.writable = true;
		out.push_back(std::move(info));
	}
	return true;
}

bool VST2Instance::setParameter(uint32_t id, double normalized, double& actual, wstring& display)
{
	display.clear();
	if (effect == NULL || id >= static_cast<uint32_t>((max)(0, effect->num_params))
		|| effect->get_parameter == NULL || effect->set_parameter == NULL)
		return false;

	const int index = static_cast<int>(id);
	effect->set_parameter(effect.get(), index, static_cast<float>(normalized));
	actual = effect->get_parameter(effect.get(), index);
	char text[256] = {};
	effect->control(effect.get(), VST_EFFECT_OPCODE_PARAM_GET_VALUE, index, 0, text, 0.0f);
	text[255] = '\0';
	display = wintext::toWideString(vsttext::boundedString(text), CP_UTF8);
	return true;
}
}

VSTPluginInstancePtr createVST2Instance(
	const std::shared_ptr<VSTPluginLibrary>& library, VSTPluginInstance::ProcessLevel processLevel)
{
	return VSTPluginInstancePtr(new VST2Instance(library, processLevel));
}
