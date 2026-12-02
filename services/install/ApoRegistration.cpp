/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2025  EqualizerAPO-XT contributors
    SPDX-License-Identifier: GPL-2.0-or-later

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

#include "services/install/ApoRegistration.h"
#include "services/install/InstallWaitBudget.h"
#include "services/registry/RegistryPaths.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <memory>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>

#include "asio/AsioRegistration.h"
#include "devices/AbstractAPOInfo.h"
#include "platform/windows/WindowsPath.h"
#include "services/security/AudioEngineAccess.h"
#include "devices/DeviceAPOInfo.h"
#include "devices/DeviceEnumeration.h"
#include "services/registry/DeviceAPOInfoKeys.h"
#include "devices/AsioAPOInfo.h"
#include "devices/VoicemeeterAPOInfo.h"
#include "runtime/lifetime/ScopeExit.h"
#include "services/logging/Logging.h"
#include "services/logging/TaggedLogger.h"
#include "services/registry/WindowsRegistry.h"
#include "services/windows/AudioServiceNames.h"
#include "services/windows/WindowsService.h"
#include "services/windows/AudioServiceNames.h"
#include "services/shell/StartMenuShortcuts.h"
#include "services/install/ComSelfRegistration.h"
#include "platform/windows/GuidText.h"

using std::wstring;

namespace
{
// The one spelling lives in services/registry/RegistryPaths.h;
// DeviceAPOInfoKeys.h composes on the same macro.
constexpr const wchar_t* kRegPath = APP_REGPATH;

// Audit #250 F018: the shared path vocabulary lives in WindowsPath.h.
using pathutil::joinPath;
using pathutil::fileExists;
using pathutil::createDirectoryRecursive;

constexpr logging::TaggedLogger logLine(L"ApoRegistration");

bool equalPathCharacter(wchar_t left, wchar_t right)
{
	return std::towlower(left) == std::towlower(right);
}

std::wstring normalizedPathText(std::wstring value)
{
	std::replace(value.begin(), value.end(), L'/', L'\\');
	while (!value.empty() && value.back() == L'\\')
		value.pop_back();
	return value;
}

bool isPathUnderDirectory(const std::wstring& path, const std::wstring& directory)
{
	const std::wstring candidate = normalizedPathText(path);
	const std::wstring parent = normalizedPathText(directory);
	if (candidate.size() < parent.size() || parent.empty()
		|| !std::equal(parent.begin(), parent.end(), candidate.begin(), equalPathCharacter))
		return false;
	return candidate.size() == parent.size() || candidate[parent.size()] == L'\\';
}

bool containsPathText(const std::wstring& value, const std::wstring& path)
{
	const std::wstring candidate = normalizedPathText(value);
	const std::wstring needle = normalizedPathText(path);
	return !needle.empty() && std::search(candidate.begin(), candidate.end(), needle.begin(), needle.end(),
		equalPathCharacter) != candidate.end();
}
}

int ApoRegistration::registerComServer(const std::wstring& dllPath, bool unregister)
{
	// Both install and recovery use this helper, which logs load, lookup
	// and entry-point failures itself.
	const HRESULT hr = winutil::selfRegisterComServer(L"ApoRegistration", dllPath, unregister);
	return SUCCEEDED(hr) ? 0 : static_cast<int>(hr);
}

ApoRegistration::Result ApoRegistration::writeAppInstallRegistry(
	const std::wstring& installDir, const std::wstring& configDir,
	IRegistry& registry)
{
	try
	{
		registry.createKey(kRegPath);
		registry.writeValue(kRegPath, installPathValueName, installDir);

		// Audit #250 F034: an ignored failure here used to report Success
		// while ConfigPath pointed at a directory that does not exist -
		// "installed but doing nothing".
		if (!createDirectoryRecursive(configDir))
		{
			logLine(L"ERR", L"Could not create config directory %s",
				configDir.c_str());
			return Result::RegistryFailed;
		}

		if (!configDir.empty() && !registry.valueExists(kRegPath, configPathValueName))
			registry.writeValue(kRegPath, configPathValueName, configDir);

		if (!registry.valueExists(kRegPath, enableTraceValueName))
			registry.writeValue(kRegPath, enableTraceValueName, L"false");

		checkProtectedAudioDG(true, registry);
	}
	catch (const RegistryError& e)
	{
		logLine(L"ERR", L"Registry write failed: %s", e.getMessage().c_str());
		return Result::RegistryFailed;
	}
	return Result::Success;
}

ApoRegistration::Result ApoRegistration::writeMissingConfigFallback(const std::wstring& installDir,
	IRegistry& registry)
{
	try
	{
		if (registry.keyExists(kRegPath) && registry.valueExists(kRegPath, configPathValueName))
			return Result::Success;
	}
	catch (const RegistryError& e)
	{
		// An unreadable value is not evidence that it is absent.
		logLine(L"ERR", L"Could not check ConfigPath after migration: %s", e.getMessage().c_str());
		return Result::RegistryFailed;
	}
	// The existing role checks absence again before writing. No caller-supplied
	// profile directory enters this fallback.
	return writeAppInstallRegistry(installDir, joinPath(installDir, L"config"), registry);
}

void ApoRegistration::cleanupAppRegistry(const std::wstring& installDir, IRegistry& registry)
{
	try
	{
		if (registry.valueExists(protectedDGKeyPath, protectedDGValueName))
			registry.deleteValue(protectedDGKeyPath, protectedDGValueName);
	}
	catch (const RegistryError& e)
	{
		logLine(L"WARN", L"Failed to clean DisableProtectedAudioDG: %s", e.getMessage().c_str());
	}

	for (const wchar_t* valueName : {installPathValueName, migratedFromValueName, migrationStampValueName, migratedFilesValueName})
	{
		try
		{
			if (registry.keyExists(kRegPath) && registry.valueExists(kRegPath, valueName))
				registry.deleteValue(kRegPath, valueName);
		}
		catch (const RegistryError& e)
		{
			logLine(L"WARN", L"Failed to clean %s: %s", valueName, e.getMessage().c_str());
		}
	}

	try
	{
		if (registry.keyExists(kRegPath) && registry.valueExists(kRegPath, configPathValueName))
		{
			const std::wstring configPath = registry.readValue(kRegPath, configPathValueName);
			if (isPathUnderDirectory(configPath, installDir))
				registry.deleteValue(kRegPath, configPathValueName);
		}
	}
	catch (const RegistryError& e)
	{
		logLine(L"WARN", L"Failed to clean ConfigPath: %s", e.getMessage().c_str());
	}

	try
	{
		const std::wstring autoStartKey = eapo::asio::AsioRegistration::autoStartKey();
		const std::wstring autoStartName = eapo::asio::AsioRegistration::autoStartValueName();
		if (registry.keyExists(autoStartKey) && registry.valueExists(autoStartKey, autoStartName)
			&& containsPathText(registry.readValue(autoStartKey, autoStartName), installDir))
		{
			registry.deleteValue(autoStartKey, autoStartName);
		}
	}
	catch (const RegistryError& e)
	{
		logLine(L"WARN", L"Failed to clean the engine host autostart value: %s", e.getMessage().c_str());
	}

	try
	{
		if (registry.keyExists(kRegPath) && registry.keyEmpty(kRegPath))
			registry.deleteKey(kRegPath);
	}
	catch (const RegistryError& e)
	{
		logLine(L"WARN", L"Failed to remove EqualizerAPO registry key: %s", e.getMessage().c_str());
	}
}

ApoRegistration::Result ApoRegistration::finishInstallWithAccess(const std::function<bool()>& grantAccess,
	const std::function<Result()>& finish)
{
	const bool accessGranted = grantAccess();
	const Result result = finish();
	return result == Result::Success && !accessGranted ? Result::AclFailed : result;
}

bool ApoRegistration::hookCanComplete(Result result)
{
	// Report ACL failures without aborting a package install (audit #467 TD-18).
	return result == Result::Success || result == Result::AclFailed;
}

ApoRegistration::Result ApoRegistration::install(const std::wstring& installDir, const std::wstring& configDir,
	IRegistry& registry, bool installGrantsPrepared)
{
	// Both hooks write HKLM and rewrite ACLs on the install tree, so they only
	// work elevated. That was an assumption nothing checked: an unelevated run
	// failed later, one operation at a time, with a registry error that says
	// nothing about elevation. Say it once, at the top, and keep going - the
	// hooks are invoked by the installer and a refusal here would break an
	// install that Windows may still be able to complete.
	if (!AudioEngineAccess::isElevated())
		logLine(L"WARN", L"install() is running unelevated; HKLM writes and ACL grants will fail");

	std::wstring dllPath = joinPath(installDir, L"EqualizerAPO.dll");
	if (!fileExists(dllPath))
	{
		logLine(L"ERR", L"EqualizerAPO.dll not found at %s", dllPath.c_str());
		return Result::DllNotFound;
	}

	const Result registryResult = writeAppInstallRegistry(installDir,
		configDir, registry);
	if (registryResult != Result::Success)
		return registryResult;

	// audiodg.exe loads EqualizerAPO.dll via the COM InprocServer32 path written
	// below, and when Velopack installs the app under %LocalAppData% the default
	// ACL only grants the installing user and Administrators - so the audio engine
	// cannot map the DLL and the symptom the user sees is GetMixFormat or
	// Initialize returning E_ACCESSDENIED in DeviceSelector. Widen the tree before
	// any APO registration takes effect. Who gets what, and the trust boundary the
	// grant relies on, are in services/security/AudioEngineAccess.cpp.
	// With no unelevated parent, retain today's grants: Velopack was launched
	// elevated and installed into that account's own LocalAppData. This assumes
	// that tree is not writable by another standard user. A prepared hand-off
	// skips both recursive grants below; its user already applied the ACEs.
	return finishInstallWithAccess([&] {
		if (!shouldGrantInstallAccess(installGrantsPrepared))
			return true;
		const AudioEngineAccess::Grant installGrant = AudioEngineAccess::grantEngineAccess(installDir);
		if (installGrant != AudioEngineAccess::Grant::Applied)
			logLine(L"WARN", L"Install root access grant %s, continuing", AudioEngineAccess::describe(installGrant));
		// secureConfigDir already logs which grant failed. Attempt both grants.
		const bool configGranted = secureConfigDir(joinPath(installDir, L"config"));
		return installGrant == AudioEngineAccess::Grant::Applied && configGranted;
	}, [&] {
		// Refresh even an existing registration: a new DLL may publish new COM
		// metadata while keeping the same file path and CLSIDs.
		const auto verification = verify(registry, true, true);
		if (verification.repairResult != Result::Success)
			return verification.repairResult;

		// Velopack's vpk pack only emits a shortcut for --mainExe (Editor.exe).
		// DeviceSelector is the elevated companion that performs per-device APO
		// install/uninstall, so it needs its own Start Menu entry. We create it
		// here in the install hook because the hook runs elevated and can write
		// to the Public Programs folder.
		if (!StartMenuShortcuts::create(installDir))
			logLine(L"WARN", L"Failed to create DeviceSelector start menu shortcut");

		return Result::Success;
	});
}

ApoRegistration::Result ApoRegistration::uninstall(const std::wstring& installDir,
	IRegistry& registry)
{
	if (!AudioEngineAccess::isElevated())
		logLine(L"WARN", L"uninstall() is running unelevated; device APO removal and HKLM cleanup will fail");

	const bool serviceWasRunning = stopAudioService();
	// The audio service comes back on every path out of this function,
	// including an exception thrown by anything below: a hook that ends with
	// AudioSrv stopped leaves the user without sound until a reboot (audit
	// #348 TD-02).
	SCOPE_EXIT{
		if (!serviceWasRunning)
			return;
		try
		{
			// This epilogue intentionally belongs to the package hook, not
			// the /u helper. The hook has already stopped AudioSrv and must
			// rebuild the endpoint graph exactly once after every device has
			// been cleaned.
			try
			{
				WindowsServiceControl::restart(audioEndpointBuilderServiceName, installwait::remaining(4000));
			}
			catch (const WindowsServiceError& e)
			{
				logLine(L"WARN", L"Failed to restart AudioEndpointBuilder; a reboot may be needed to fully apply the removal: %s", e.getMessage().c_str());
			}
			startAudioService();
		}
		catch (...)
		{
			logLine(L"ERR", L"Restarting the audio services after the uninstall failed");
		}
	};

	const Result deviceResult = uninstallAllDeviceApos([](const std::wstring& message) {
		logLine(L"ERR", L"Failed to uninstall APO from device: %s", message.c_str());
	}, registry);

	std::wstring dllPath = joinPath(installDir, L"EqualizerAPO.dll");
	if (fileExists(dllPath))
	{
		int rc = registerComServer(dllPath, true);
		if (rc != 0)
			logLine(L"WARN", L"DllUnregisterServer returned 0x%08X, continuing", rc);
	}

	cleanupAppRegistry(installDir, registry);

	if (!StartMenuShortcuts::remove())
		logLine(L"WARN", L"Failed to remove start menu shortcuts");

	return deviceResult;
}

ApoRegistration::Result ApoRegistration::uninstallAllDeviceApos(const DeviceUninstallErrorSink& errorSink,
	IRegistry& registry, const EndpointProbe& probe)
{
	Result result = Result::Success;
	unsigned removedItems = 0;
	unsigned failures = 0;
	auto report = [&](const std::wstring& message) {
		++failures;
		if (errorSink)
			errorSink(message);
		result = Result::DeviceUninstallFailed;
	};
	// Enumeration reports unreadable entries; each uninstall still has its own
	// guard so a failed operation does not stop the sweep (audit #467 TD-34).
	auto guarded = [&](const std::wstring& what, const auto& step) {
		try
		{
			step();
		}
		catch (const WideError& e)
		{
			report(what.empty() ? e.getMessage() : what + L": " + e.getMessage());
		}
	};
	auto uninstallInfo = [&](const std::wstring& what, AbstractAPOInfo& info) {
		guarded(what, [&] {
			if (info.isInstalled())
			{
				info.uninstall();
				++removedItems;
				logLine(L"INFO", L"Uninstall sweep removed APO from %s", what.c_str());
			}
		});
	};

	for (int inputPass = 0; inputPass <= 1; inputPass++)
	{
		const bool input = inputPass == 1;
		const auto enumeration = DeviceEnumeration::enumerate(input, registry, probe,
			DeviceEnumeration::Unreadable::ReportFailure, DeviceEnumeration::Purpose::Cleanup);
		for (const auto& failure : enumeration.failures)
			report(failure);
		for (const auto& info : enumeration.infos)
		{
			const std::wstring label = info->kind() == AbstractAPOInfo::Kind::Endpoint ? info->getDeviceGuid()
				: info->kind() == AbstractAPOInfo::Kind::Voicemeeter ? L"Voicemeeter" : L"ASIO";
			uninstallInfo(label, *info);
		}
	}
	logLine(L"INFO", L"Uninstall sweep removed %u item(s); %u failure(s)", removedItems, failures);
	return result;
}

// Velopack kills update hooks after 15 s (docs.velopack.io/integrating/hooks).
// Obsolete uses 4 s for the engine and its dependents; updated uses 4 s to
// stop + 4 s total to restore (including a retry after a failed stop). These
// replace the old 3 + 3 s AudioSrv-only waits because the engine must exit.
// Uninstall retains 3 s AudioSrv stop + 4 s endpoint rebuild + 3 s start.
// All waits also share the hook's 12 s deadline with ACL subprocesses.
ApoRegistration::Result ApoRegistration::runWithAudioStopped(const std::function<bool()>& stop,
	const std::function<Result()>& step, const std::function<bool()>& start)
{
	bool restartOwed = stop();
	auto restart = [&] {
		if (!restartOwed)
			return true;
		restartOwed = false;
		try
		{
			return start();
		}
		catch (...)
		{
			logLine(L"ERR", L"Restarting the audio engine after the update failed");
			return false;
		}
	};
	// A throwing install/migration step must not leave AudioSrv stopped
	// (audit #467 TD-13, testUpdateHookRestartsAfterThrow).
	SCOPE_EXIT{ restart(); };
	const Result result = step();
	const bool restarted = restart();
	return !restarted && hookCanComplete(result) ? Result::ServiceFailed : result;
}

const ApoRegistration::AudioEngineServices& ApoRegistration::systemAudioEngineServices()
{
	static const AudioEngineServices services{
		WindowsServiceControl::stopWithDependents,
		WindowsServiceControl::start,
		WindowsServiceControl::restart,
		[](const std::wstring& message) { logLine(L"ERR", L"%s", message.c_str()); },
		WindowsServiceControl::stoppedAutoStartDependents
	};
	return services;
}

bool ApoRegistration::stopAudioEngine(AudioEngineState& state, const AudioEngineServices& services)
{
	state.active = false;
	state.stopFailed = false;
	state.activeDependents.clear();
	try
	{
		services.stop(audioEndpointBuilderServiceName, installwait::remaining(4000), &state.active, state.activeDependents);
		logLine(L"INFO", L"Stopped AudioEndpointBuilder and its active dependents");
	}
	catch (const WindowsServiceError& e)
	{
		// A failure before querying the state still owes a recovery attempt.
		// Do not abort the update or silently leave the old DLL in audiodg.
		state.stopFailed = true;
		services.error(L"Failed to stop " + std::wstring(audioEndpointBuilderServiceName) + L": " + e.getMessage());
	}
	return state.active || state.stopFailed || state.resumePreviousHook;
}

bool ApoRegistration::startAudioEngine(const AudioEngineState& state, const AudioEngineServices& services)
{
	if (!state.active && !state.stopFailed && !state.resumePreviousHook)
		return true;
	installwait::Budget restoreBudget(4000);
	bool restored = true;
	std::vector<std::wstring> attempted;
	auto attempt = [&](const wchar_t* action, const std::wstring& name, const auto& operation) {
		attempted.push_back(name);
		try
		{
			operation(name, installwait::remaining(4000));
			return true;
		}
		catch (const WindowsServiceError& e)
		{
			restored = false;
			services.error(std::wstring(L"Failed to ") + action + L" " + name + L": " + e.getMessage());
			return false;
		}
	};
	if (state.stopFailed)
	{
		// A bare start on an already-running builder would retain the old DLL.
		// If the retry itself partly stops services, still try to restore audio.
		if (!attempt(L"restart", audioEndpointBuilderServiceName, services.restart))
			attempt(L"start", audioEndpointBuilderServiceName, services.start);
	}
	else
		attempt(L"start", audioEndpointBuilderServiceName, services.start);

	// There is no cross-process service snapshot in the old obsolete hook.
	// Updated retains its existing obligation to start AudioSrv even if the
	// previous executable stopped it. StartService never enables a disabled
	// service. Other captured dependents are restored only within this hook.
	const bool startAudio = state.resumePreviousHook || state.stopFailed
		|| std::find(state.activeDependents.begin(), state.activeDependents.end(), audioServiceName) != state.activeDependents.end();
	if (startAudio)
		attempt(L"start", audioServiceName, services.start);
	for (auto it = state.activeDependents.rbegin(); it != state.activeDependents.rend(); ++it)
	{
		if (*it != audioServiceName)
			attempt(L"start", *it, services.start);
	}

	if ((state.resumePreviousHook || state.stopFailed) && services.stoppedAutoStartDependents)
	{
		// The old version's obsolete hook runs in another process and cannot hand
		// over the services it stopped. Restart every stopped auto-start dependent
		// of AudioEndpointBuilder that this hook has not tried yet (issue #478).
		try
		{
			for (const auto& name : services.stoppedAutoStartDependents(audioEndpointBuilderServiceName))
			{
				if (std::find(attempted.begin(), attempted.end(), name) != attempted.end())
					continue;
				attempted.push_back(name);
				try
				{
					services.start(name, installwait::remaining(4000));
				}
				catch (const WindowsServiceError& e)
				{
					services.error(L"Failed to start " + name + L": " + e.getMessage());
				}
			}
		}
		catch (const WindowsServiceError& e)
		{
			services.error(L"Failed to query stopped auto-start dependents of "
				+ std::wstring(audioEndpointBuilderServiceName) + L": " + e.getMessage());
		}
	}
	return restored;
}

bool ApoRegistration::stopAudioService()
{
	bool active = false;
	try
	{
		WindowsServiceControl::stop(audioServiceName, installwait::remaining(3000), &active);
		logLine(L"INFO", L"Stopped AudioSrv");
		return active;
	}
	catch (const WindowsServiceError& e)
	{
		logLine(L"ERR", L"Failed to stop AudioSrv: %s", e.getMessage().c_str());
		return active;
	}
}

bool ApoRegistration::startAudioService()
{
	try
	{
		WindowsServiceControl::start(audioServiceName, installwait::remaining(3000));
		logLine(L"INFO", L"Started AudioSrv");
		return true;
	}
	catch (const WindowsServiceError& e)
	{
		logLine(L"ERR", L"Failed to start AudioSrv: %s", e.getMessage().c_str());
		return false;
	}
}

bool ApoRegistration::secureConfigDir(const std::wstring& configDir)
{
	// Who needs what on a config directory is declared once, in
	// services/security/AudioEngineAccess.cpp, together with the check that verifies it.
	const AudioEngineAccess::Grant grant = AudioEngineAccess::grantConfigAccess(configDir);
	if (grant != AudioEngineAccess::Grant::Applied)
		logLine(L"WARN", L"Config directory access grant %s", AudioEngineAccess::describe(grant));
	return grant == AudioEngineAccess::Grant::Applied;
}


bool ApoRegistration::checkProtectedAudioDG(bool fix, IRegistry& registry)
{
	bool result = true;

	if (!registry.valueExists(protectedDGKeyPath, protectedDGValueName) || registry.readDWORDValue(protectedDGKeyPath, protectedDGValueName) != 1)
	{
		result = false;

		if (fix)
			registry.writeDWORDValue(protectedDGKeyPath, protectedDGValueName, 1);
	}

	return result;
}

ApoRegistration::Verification ApoRegistration::verify(IRegistry& registry, bool fix, bool refreshRegistration)
{
	Verification result;
	result.protectedAudioDG = checkProtectedAudioDG(fix, registry);
	const auto pre = winutil::guidToString(EQUALIZERAPO_PRE_MIX_GUID);
	const auto post = winutil::guidToString(EQUALIZERAPO_POST_MIX_GUID);
	result.registration = registry.keyExists(apoRegistrationKeyPath L"\\" + pre)
		&& registry.keyExists(apoRegistrationKeyPath L"\\" + post)
		&& registry.keyExists(clsidKeyPath L"\\" + pre)
		&& registry.keyExists(clsidKeyPath L"\\" + post);
	if (fix && (!result.registration || refreshRegistration))
	{
		const std::optional<std::wstring> installed = installedDirectory(registry);
		const std::wstring directory = installed ? *installed : pathutil::exeDirectory();
		if (directory.empty())
		{
			logLine(L"ERR", L"Could not resolve the APO installation directory");
			result.repairResult = Result::DllNotFound;
		}
		else if (registerComServer(joinPath(directory, L"EqualizerAPO.dll"), false) != 0)
			result.repairResult = Result::RegistrationFailed;
	}
	// The flags describe the state found, so recovery callers retain their
	// existing notification behavior. repairResult records a failed repair.
	return result;
}
