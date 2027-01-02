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

#include "stdafx.h"
#include "services/registry/RegistryPaths.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>
#include "services/registry/WindowsRegistry.h"
#include "services/logging/Logging.h"
#include "VSTPluginLibrary.h"
#include "PluginResidency.h"
#include "PluginCallGuard.h"
#include "VST3HostObjects.h"
#include "VST3RefCounted.h"
#include "VSTBoundedString.h"
#include "platform/windows/Win32Resource.h"
#include "platform/windows/WindowsPath.h"
#include "pluginterfaces/base/futils.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsthostapplication.h"

using namespace std;

namespace
{
// The host context a VST3 module sees before any class is instantiated
// (IPluginFactory3::setHostContext). Some plug-ins consult it for the host
// name or ask it to manufacture IMessage/IAttributeList objects during
// factory-level setup. Ported from the ripDZL fork's VST3 compatibility
// work (github.com/ripDZL/EqualizerAPO-XT/pull/1).
class VST3FactoryHostContext : public VST3RefCounted<Steinberg::Vst::IHostApplication>
{
public:
	Steinberg::tresult PLUGIN_API getName(Steinberg::Vst::String128 name) override
	{
		wcsncpy_s((wchar_t*)name, 128, L"Equalizer APO", _TRUNCATE);
		return Steinberg::kResultOk;
	}

	Steinberg::tresult PLUGIN_API createInstance(Steinberg::TUID cid, Steinberg::TUID iid, void** obj) override
	{
		return VST3HostObjects::createInstance(cid, iid, obj);
	}
};

// audit #669 TD-90: translate only exceptions from native calls, not e.g.
// a host allocation failure. A C++ throw leaves the SEH result successful.
template<class Call>
auto moduleSetupCall(const wchar_t* step, const Call& call)
{
	try
	{
		return pluginSetupCall(step, call);
	}
	catch (const PluginSetupFault&)
	{
		throw;
	}
	catch (...)
	{
		throw PluginSetupFault{step, {}};
	}
}

// The factory-3 lookup both call sites used to repeat: IPluginFactory
// predates the FUnknown casting helpers, so the iid must be spelled as a
// TUID by hand before queryInterface.
Steinberg::IPtr<Steinberg::IPluginFactory3> queryFactory3(Steinberg::IPluginFactory* factory)
{
	Steinberg::TUID factory3Iid;
	Steinberg::IPluginFactory3::iid.toTUID(factory3Iid);
	Steinberg::IPluginFactory3* rawFactory3 = nullptr;
	if (factory->queryInterface(factory3Iid, (void**)&rawFactory3) == Steinberg::kResultOk && rawFactory3 != nullptr)
		return Steinberg::IPtr<Steinberg::IPluginFactory3>::adopt(rawFactory3);
	return Steinberg::IPtr<Steinberg::IPluginFactory3>();
}
}

std::unordered_map<std::wstring, std::weak_ptr<VSTPluginLibrary>> VSTPluginLibrary::instanceMap;
std::wstring VSTPluginLibrary::defaultPluginPath;

// Guards the shared instanceMap. getInstance is called both from the GUI thread
// (VST card editors, filter GUIs) and from MainWindow's background AnalysisThread,
// which builds its own FilterEngine and resolves the same plugin libraries. The
// map is a plain unordered_map, so concurrent find/insert from those two threads
// corrupted it and crashed the Editor. A single static mutex serialises every
// lookup/insert.
static std::mutex& instanceMapMutex()
{
	static std::mutex mutex;
	return mutex;
}

// The policy and the registry behind PluginResidency.h. The registry is
// guarded by instanceMapMutex and is created on first use and never
// destroyed: emptying it at process exit would run ExitDll and FreeLibrary
// from static destruction, under the loader lock.
static std::atomic<bool> keepPluginsLoaded{false};

static std::vector<std::shared_ptr<VSTPluginLibrary>>& retainedLibraries()
{
	static auto* libraries = new std::vector<std::shared_ptr<VSTPluginLibrary>>();
	return *libraries;
}

void PluginResidency::keepLoadedForProcessLifetime(bool keep)
{
	keepPluginsLoaded.store(keep);
}

bool PluginResidency::holdsLoadedModules()
{
	lock_guard<mutex> lock(instanceMapMutex());
	return !retainedLibraries().empty();
}

void VSTPluginLibrary::retainIfKeepingLoaded(const shared_ptr<VSTPluginLibrary>& library)
{
	// isLoaded takes the library's own initMutex; it is released again before
	// instanceMapMutex is taken, so the two locks are never held together.
	if (!keepPluginsLoaded.load() || library == nullptr || !library->isLoaded())
		return;

	{
		lock_guard<mutex> lock(instanceMapMutex());
		vector<shared_ptr<VSTPluginLibrary>>& retained = retainedLibraries();
		if (find(retained.begin(), retained.end(), library) != retained.end())
			return;
		retained.push_back(library);
	}
	TraceFStatic(L"Keeping %s loaded for the life of this process", library->libPath.c_str());
}

VSTPluginLibrary::LoadResult VSTPluginLibrary::load(const wstring& libPath, const JudgedPath* path)
{
	auto library = getInstance(libPath);
	const auto status = path != nullptr ? library->initialize(*path) : library->initialize();
	// Keep the existing load diagnostic for callers that only consume status.
	// The fault belongs to this attempt, not to the shared library object.
	if (status == InitializeResult::PluginFault)
		return {std::move(library), InitializeResult::LoadingFailed, true};
	if (succeeded(status))
		retainIfKeepingLoaded(library);
	return {std::move(library), status};
}

std::shared_ptr<VSTPluginLibrary> VSTPluginLibrary::getInstance(const wstring& libPath)
{
	// These owners outlive the lock even when cache insertion throws.
	shared_ptr<VSTPluginLibrary> ptr;
	shared_ptr<VSTPluginLibrary> candidate;
	unique_lock<mutex> lock(instanceMapMutex());

	auto it = instanceMap.find(libPath);
	if (it != instanceMap.end())
		ptr = it->second.lock();

	if (ptr == nullptr)
	{
		// shared_ptr construction can delete its argument if allocation of its
		// control block fails. That destructor also takes instanceMapMutex.
		lock.unlock();
		candidate = shared_ptr<VSTPluginLibrary>(new VSTPluginLibrary(libPath));
		lock.lock();
		it = instanceMap.find(libPath);
		if (it != instanceMap.end())
			ptr = it->second.lock();
		if (ptr == nullptr)
		{
			ptr = candidate;
			instanceMap[libPath] = ptr;
		}
	}

	return ptr;
}

size_t VSTPluginLibrary::cachedLibraryCountForTesting()
{
	lock_guard<mutex> lock(instanceMapMutex());
	return instanceMap.size();
}

wstring VSTPluginLibrary::getDefaultPluginPath()
{
	// config::readVSTPlugin resolves relative library paths through this lazily
	// initialised static, and the reader runs on both the GUI thread and the
	// AnalysisThread, so the first-call assignment must be serialised too.
	static std::mutex defaultPathMutex;
	lock_guard<mutex> lock(defaultPathMutex);

	if (defaultPluginPath == L"")
	{
		std::optional<wstring> installPath;
		try
		{
			installPath = installedDirectory(systemRegistry());
			if (!installPath)
				LogFStatic(L"No InstallPath value - falling back to the executable directory for VST plugins");
		}
		catch (const RegistryError& e)
		{
			// No installed EqualizerAPO (dev tree, CI runner). The exception
			// must not escape: callers (parsing any VSTPlugin line with a
			// relative path, or building a VST row editor) do not expect it
			// and would terminate the Editor outright. Fall back to a
			// VSTPlugins folder beside the executable; installed systems have
			// the registry value and never take this path.
			LogFStatic(L"%s - falling back to the executable directory for VST plugins", e.getMessage().c_str());
		}
		if (installPath)
			defaultPluginPath = *installPath + L"\\VSTPlugins";
		else
		{
			const wstring exeDirectory = pathutil::exeDirectory();
			defaultPluginPath = (exeDirectory.empty() ? wstring(L".") : exeDirectory) + L"\\VSTPlugins";
		}
	}

	return defaultPluginPath;
}

std::wstring VSTPluginLibrary::getLibPath()
{
	return libPath;
}

std::wstring VSTPluginLibrary::getLoadPath()
{
	return resolveVST3ModulePath(libPath);
}

bool VSTPluginLibrary::isVST3() const
{
	return vst3;
}

Steinberg::IPluginFactory* VSTPluginLibrary::getFactory() const
{
	return factory.get();
}

const Steinberg::PClassInfo& VSTPluginLibrary::getVST3ClassInfo() const
{
	return vst3ClassInfo;
}

const std::string& VSTPluginLibrary::getVST3SubCategories() const
{
	return vst3SubCategories;
}

bool VSTPluginLibrary::loadFunctions()
{
	// A single exported ABI decides the format, so a raw VST3 module renamed to
	// .dll still works. When both entry points exist, the product extension is
	// authoritative: vendors such as Kilohearts ship one binary as both products,
	// every DAW treats its .dll as VST2, and configurations saved before 8cad1bf0
	// contain VST2 state for those files.
	GetPluginFactory = (getPluginFactoryFunc)GetProcAddress(module.get(), "GetPluginFactory");
	VSTPluginMain = (vstPluginMain)GetProcAddress(module.get(), "VSTPluginMain");
	const bool hasVst3EntryPoint = GetPluginFactory != nullptr;
	const bool hasVst2EntryPoint = VSTPluginMain != nullptr;
	if (hasVst3EntryPoint && hasVst2EntryPoint)
	{
		wchar_t extension[_MAX_EXT];
		_wsplitpath_s(libPath.c_str(), nullptr, 0, nullptr, 0, nullptr, 0, extension, _MAX_EXT);
		vst3 = _wcsicmp(extension, L".vst3") == 0;
	}
	else
		vst3 = hasVst3EntryPoint;

	if (vst3)
	{
		// InitDll/ExitDll are optional in the module ABI; only
		// GetPluginFactory is mandatory.
		InitDll = (vst3ModuleEntryFunc)GetProcAddress(module.get(), "InitDll");
		ExitDll = (vst3ModuleEntryFunc)GetProcAddress(module.get(), "ExitDll");
		VSTPluginMain = nullptr;
		return hasVst3EntryPoint;
	}

	GetPluginFactory = nullptr;
	InitDll = nullptr;
	ExitDll = nullptr;
	return hasVst2EntryPoint;
}

AbstractLibrary::InitializeResult VSTPluginLibrary::customInitialize(const JudgedPath& path)
{
	if (!vst3)
		return InitializeResult::AlreadyLoaded;
	moduleKey = vst::FaultKey(path, {}, {});

	Steinberg::IPtr<Steinberg::IPluginFactory3> factory3;
	Steinberg::IPtr<Steinberg::IPluginFactory2> factory2;
	try
	{
		// Standard Windows VST3 module lifecycle: InitDll before the factory,
		// ExitDll after the last release. A module that exports InitDll may
		// legitimately refuse to load. On every failure path below the caller
		// (AbstractLibrary::initialize) runs customUninitialize(), which unwinds
		// whatever this method managed to set up.
		if (InitDll != nullptr)
		{
			if (!moduleSetupCall(L"InitDll", InitDll))
				return InitializeResult::LoadingFailed;
			vst3ModuleInitialized = true;
		}

		factory.reset(moduleSetupCall(L"GetPluginFactory", GetPluginFactory));
		if (!factory)
			return InitializeResult::FunctionsMissing;

		factory3 = Steinberg::IPtr<Steinberg::IPluginFactory3>::adopt(moduleSetupCall(L"query factory3", [&] {
			return queryFactory3(factory.get()).take();
		}));
		if (factory3)
		{
			vst3FactoryHostContext = Steinberg::IPtr<Steinberg::FUnknown>::adopt(
				static_cast<Steinberg::Vst::IHostApplication*>(new VST3FactoryHostContext()));
			const Steinberg::tresult hostContextResult = moduleSetupCall(L"setHostContext", [&] {
				return factory3->setHostContext(vst3FactoryHostContext.get());
			});
			if (hostContextResult != Steinberg::kResultOk)
			{
				LogF(L"IPluginFactory3::setHostContext returned 0x%08X for %s; continuing",
					static_cast<unsigned int>(hostContextResult), libPath.c_str());
			}
			moduleSetupCall(L"factory3 release", [&] { return factory3.take()->release(); });
		}

		for (Steinberg::int32 i = 0; i < moduleSetupCall(L"countClasses", [&] { return factory->countClasses(); }); i++)
		{
			Steinberg::PClassInfo info = {};
			if (moduleSetupCall(L"getClassInfo", [&] { return factory->getClassInfo(i, &info); }) == Steinberg::kResultOk
				&& vsttext::boundedString(info.category) == kVstAudioEffectClass)
			{
				vst3ClassInfo = info;
				vst3SubCategories.clear();
				Steinberg::TUID factory2Iid;
				Steinberg::IPluginFactory2::iid.toTUID(factory2Iid);
				Steinberg::IPluginFactory2* rawFactory2 = nullptr;
				if (moduleSetupCall(L"query factory2", [&] {
					return factory->queryInterface(factory2Iid, (void**)&rawFactory2);
				}) == Steinberg::kResultOk && rawFactory2 != nullptr)
				{
					factory2 = Steinberg::IPtr<Steinberg::IPluginFactory2>::adopt(rawFactory2);
					Steinberg::PClassInfo2 info2 = {};
					if (moduleSetupCall(L"getClassInfo2", [&] {
						return factory2->getClassInfo2(i, &info2);
					}) == Steinberg::kResultOk)
						vst3SubCategories = vsttext::boundedString(info2.subCategories);
					moduleSetupCall(L"factory2 release", [&] { return factory2.take()->release(); });
				}
				return InitializeResult::AlreadyLoaded;
			}
		}

		return InitializeResult::FunctionsMissing;
	}
	catch (const PluginSetupFault& fault)
	{
		// audit #669 TD-90: customUninitialize must not call a faulted
		// factory, including its release and ExitDll entry points.
		factory3.take();
		factory2.take();
		static_cast<void>(factory.release());
		vst3ModuleInitialized = false;
		if (fault.result)
			LogF(L"VST3 plugin %s threw a C++ exception during initialization in %s.", libPath.c_str(), fault.step);
		else
			LogF(L"VST3 plugin %s raised a structured exception during initialization in %s (0x%08lX).",
				libPath.c_str(), fault.step, fault.result.exceptionCode);
		return InitializeResult::PluginFault;
	}
}

bool VSTPluginLibrary::customUninitialize() noexcept
{
	return releasePluginFactory();
}

bool VSTPluginLibrary::releasePluginFactory() noexcept
{
	bool released = !abandoned.load(std::memory_order_acquire);
	if (released)
	{
		// Reverse of customInitialize: detach the host context while the factory
		// is alive, drop the factory, then let the module tear itself down.
		// audit #711 TD-181: FaultExitDll.vst3 dies here, both refused and after
		// it ran (aModuleThatDiesInExitDllStaysOut). Raw calls only: an owner
		// would call the module again while unwinding.
		const PluginCallResult result = pluginCallGuarded([&] {
			if (factory && vst3FactoryHostContext != nullptr)
			{
				if (auto* factory3 = queryFactory3(factory.get()).take())
				{
					factory3->setHostContext(nullptr);
					factory3->release();
				}
			}
			if (factory)
				factory->release();
			if (vst3ModuleInitialized && ExitDll != nullptr)
				ExitDll();
		});
		released = static_cast<bool>(result);
		if (!released)
		{
			moduleKey.recordModule();
			LogF(L"The VST plugin %s crashed while it was being unloaded (0x%08lX) and was left loaded.",
				libPath.c_str(), result.exceptionCode);
		}
	}
	static_cast<void>(factory.release());
	// A module that stays mapped may still hold the context.
	if (released)
		vst3FactoryHostContext.reset();
	else
		vst3FactoryHostContext.take();
	vst3ModuleInitialized = false;
	GetPluginFactory = nullptr;
	VSTPluginMain = nullptr;
	return released;
}

VSTPluginLibrary::~VSTPluginLibrary()
{
	// AbstractLibrary's base destructor unloads the module after this derived
	// destructor returns. Release module-owned VST3 objects while their code is
	// still resident.
	if (!releasePluginFactory())
		static_cast<void>(module.release());

	lock_guard<mutex> lock(instanceMapMutex());
	const auto it = instanceMap.find(libPath);
	// A concurrent getInstance may already have replaced this expired entry.
	if (it != instanceMap.end() && it->second.expired())
		instanceMap.erase(it);
}

VSTPluginLibrary::VSTPluginLibrary(const wstring& libPath)
	: libPath(libPath)
{
	wchar_t extension[_MAX_EXT];
	_wsplitpath_s(libPath.c_str(), NULL, 0, NULL, 0, NULL, 0, extension, _MAX_EXT);
	vst3 = _wcsicmp(extension, L".vst3") == 0;
	// Bundle discovery happens only inside the judged, handle-relative walk.
}

wstring VSTPluginLibrary::resolveVST3ModulePath(const wstring& libPath)
{
	const auto target = ConfigFileReference::library(L"", libPath, L"");
	return target.path.empty() ? libPath : target.path.path();
}
