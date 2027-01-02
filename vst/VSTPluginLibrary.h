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

#include <atomic>
#include <memory>
#include <queue>
#include <string>
#include <unordered_map>
#include "AbstractLibrary.h"
#include "FaultQuarantine.h"
// aeffectx.h for the VST2 entry-point signature and the two base VST3 headers for
// the factory this class owns. It deliberately does not include
// VSTPluginInstance.h: nothing here refers to an instance.
#include "aeffectx.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/smartpointer.h"

class VSTPluginLibrary : public AbstractLibrary
{
public:
	~VSTPluginLibrary() override;

	static std::shared_ptr<VSTPluginLibrary> getInstance(const std::wstring& libPath);
	static std::wstring getDefaultPluginPath();
	static size_t cachedLibraryCountForTesting();
	struct LoadResult
	{
		std::shared_ptr<VSTPluginLibrary> library;
		InitializeResult status = InitializeResult::LoadingFailed;
		bool succeeded() const { return AbstractLibrary::succeeded(status); }
	};
	// Gets the shared library, initializes it and retains a successful load
	// according to PluginResidency. A supplied judgment stays pinned by the
	// caller; otherwise the path is judged here, on the loading thread.
	static LoadResult load(const std::wstring& libPath, const JudgedPath* path = nullptr);

	std::wstring getLibPath() override;
	std::wstring getLoadPath() override;
	bool isVST3() const;

	typedef vst_effect_t* (* vstPluginMain)(vst_host_callback_t audioMaster);
	vstPluginMain VSTPluginMain = nullptr;
	typedef Steinberg::IPluginFactory* (PLUGIN_API* getPluginFactoryFunc)();
	getPluginFactoryFunc GetPluginFactory;
	Steinberg::IPluginFactory* getFactory() const;
	const Steinberg::PClassInfo& getVST3ClassInfo() const;
	// The audio class's PClassInfo2 subCategories string ("Fx|Up-Downmix"
	// etc.), empty when the factory only provides the basic class info. The
	// host uses it to recognize upmixer-type plugins whose input bus must
	// stay stereo while the output bus spans the device.
	const std::string& getVST3SubCategories() const;
	// An instance was left behind unreleased. Its objects, and any thread it
	// still has, live in the module: it stays mapped for the rest of the
	// process, and neither its factory nor ExitDll is called again.
	void abandon() noexcept { abandoned.store(true, std::memory_order_release); }
	bool isAbandoned() const noexcept { return abandoned.load(std::memory_order_acquire); }

protected:
	bool loadFunctions() override;
	InitializeResult customInitialize(const JudgedPath& path) override;
	bool customUninitialize() noexcept override;

private:
	using AbstractLibrary::initialize;
	static void retainIfKeepingLoaded(const std::shared_ptr<VSTPluginLibrary>& library);

	struct FactoryDeleter
	{
		void operator()(Steinberg::IPluginFactory* value) const noexcept
		{
			if (value != nullptr)
				value->release();
		}
	};

	VSTPluginLibrary(const std::wstring& libPath);
	bool releasePluginFactory() noexcept;
	static std::wstring resolveVST3ModulePath(const std::wstring& libPath);
	static std::unordered_map<std::wstring, std::weak_ptr<VSTPluginLibrary>> instanceMap;
	static std::wstring defaultPluginPath;
	std::wstring libPath;
	// Before loading this is an extension hint for metadata callers. A single
	// exported ABI replaces it; when both entry points exist, .vst3 selects VST3
	// and every other extension selects VST2. Vendors such as Kilohearts ship one
	// binary for both products, DAWs treat its .dll as VST2, and configurations
	// saved before 8cad1bf0 contain VST2 state for those files. Bundle discovery
	// is done by ConfigFileReference, independently of this hint.
	bool vst3 = false;
	std::unique_ptr<Steinberg::IPluginFactory, FactoryDeleter> factory;
	// The factory-level host context handed to IPluginFactory3::setHostContext
	// before any class is created; some plug-ins refuse to instantiate without
	// one. Owned here (IPtr) and detached from the factory before the factory
	// itself is released.
	Steinberg::IPtr<Steinberg::FUnknown> vst3FactoryHostContext;
	// InitDll/ExitDll are plain C (cdecl) exports in Steinberg's Windows module
	// ABI. PLUGIN_API is __stdcall on Win32, where the mismatch would corrupt
	// the stack (x64/ARM64 mask it); keep the raw calling convention.
	typedef bool (* vst3ModuleEntryFunc)();
	vst3ModuleEntryFunc InitDll = nullptr;
	vst3ModuleEntryFunc ExitDll = nullptr;
	bool vst3ModuleInitialized = false;
	vst::FaultKey moduleKey;
	std::atomic<bool> abandoned{false};
	Steinberg::PClassInfo vst3ClassInfo;
	std::string vst3SubCategories;
};
