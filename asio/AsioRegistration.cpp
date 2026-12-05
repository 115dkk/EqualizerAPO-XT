/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "asio/AsioRegistration.h"

#include "asio/DriverNameText.h"
#include "asio/HostLaunch.h"
#include "services/registry/RegistryPaths.h"
#include "platform/windows/GuidText.h"
#include "runtime/errors/WideError.h"
#include "services/registry/ClsidRegistration.h"
#include "services/registry/RegistryError.h"

namespace eapo::asio
{
	namespace
	{
		const wchar_t* const suffix = L" (EQ APO XT)";
		const wchar_t* const clsidValue = L"CLSID";
		const wchar_t* const descriptionValue = L"Description";
		const wchar_t* const className = L"EQ APO XT driver wrapper";

		void deleteKeyIfPresent(IRegistry& registry, const std::wstring& key)
		{
			if (registry.keyExists(key))
				registry.deleteKey(key);
		}

		// A braced GUID and nothing else. CLSIDFromString would also accept a
		// ProgID and look it up; IIDFromString takes only the GUID form.
		bool parseGuid(const std::wstring& text, GUID& guid)
		{
			return !text.empty() && SUCCEEDED(IIDFromString(text.c_str(), &guid));
		}

		// The wrapper CLSID of a target, refused when the target's CLSID is
		// not a GUID: the empty result would name the CLSID root itself, and
		// registerWrapper would write the class values there (audit #348
		// TD-45).
		std::wstring requireWrapperClsid(const AsioTarget& target)
		{
			const std::wstring wrapperClsid = AsioRegistration::wrapperClsidFor(target.clsid);
			if (wrapperClsid.empty())
				throw WideError(L"The ASIO target " + target.name + L" has a CLSID that is not a GUID: " + target.clsid);
			return wrapperClsid;
		}

		std::wstring widenAscii(const std::string& text)
		{
			return std::wstring(text.begin(), text.end());
		}

		// Whether an entry under the ASIO root points at this wrapper CLSID.
		// A key whose CLSID cannot be read as text (another installer's broken
		// entry) points nowhere: the lookups by CLSID walk every entry, and one
		// such key must not end the Device Selector's list of drivers.
		bool pointsAt(const IRegistry& registry, const std::wstring& key, const std::wstring& wrapperClsid)
		{
			try
			{
				return registry.valueExists(key, clsidValue)
					&& _wcsicmp(registry.readValue(key, clsidValue).c_str(), wrapperClsid.c_str()) == 0;
			}
			catch (const RegistryError&)
			{
				return false;
			}
		}
	}

	namespace AsioRegistration
	{
		std::wstring asioRoot(bool wow6432)
		{
			return wow6432 ? L"HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\ASIO" : L"HKEY_LOCAL_MACHINE\\SOFTWARE\\ASIO";
		}

		std::wstring classesClsidRoot(bool wow6432)
		{
			return wow6432 ? L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Classes\\WOW6432Node\\CLSID"
				: clsidKeyPath;
		}

		std::wstring entryNameFor(const std::wstring& targetName)
		{
			return targetName + suffix;
		}

		bool isWrapperEntry(const std::wstring& entryName)
		{
			const std::wstring tail(suffix);
			return entryName.ends_with(tail);
		}

		std::wstring wrapperClsidFor(const std::wstring& targetClsid)
		{
			GUID guid = {};
			if (!parseGuid(targetClsid, guid))
				return std::wstring();
			// Flip a fixed pattern into the target's id and stamp it as a
			// random-style (version 4) GUID, so the derived id can never equal
			// another driver's registered id by accident.
			guid.Data1 ^= 0x5845514fu;
			guid.Data2 ^= 0x4150u;
			guid.Data3 = static_cast<unsigned short>((guid.Data3 & 0x0fffu) | 0x4000u);
			guid.Data4[0] = static_cast<unsigned char>((guid.Data4[0] & 0x3fu) | 0x80u);
			guid.Data4[7] ^= 0x58u;
			return winutil::guidToString(guid);
		}

		AsioTarget endpointTarget(const std::wstring& endpointGuid, const std::wstring& connectionName, const std::wstring& deviceName)
		{
			AsioTarget target;
			// ASIO applications read the entry's name as a narrow string in a
			// code page of their own choosing, so it is printable ASCII
			// (asio/DriverNameText.h, #575); a name that already is keeps its
			// exact form.
			const std::wstring device = widenAscii(drivername::asciiName(deviceName));
			const std::wstring connection = widenAscii(drivername::asciiName(connectionName));
			std::wstring name = device.empty() ? connection : (connection.empty() ? device : device + L" - " + connection);
			// Nothing of either name survived (symbols only, or a Windows
			// without ICU): the endpoint GUID's first group tells entries apart.
			if (name.empty() && !(deviceName.empty() && connectionName.empty()))
				name = L"Endpoint " + endpointGuid.substr(endpointGuid.starts_with(L"{") ? 1 : 0, 8);
			for (wchar_t& c : name)
				if (c == L'\\')
					c = L'/';
			target.name = name;
			target.clsid = endpointGuid;
			target.description = name;
			return target;
		}

		std::vector<AsioTarget> enumerateTargets(const IRegistry& registry)
		{
			std::vector<AsioTarget> targets;
			const std::wstring root = asioRoot(false);
			if (!registry.keyExists(root))
				return targets;
			for (const std::wstring& name : registry.enumSubKeys(root))
			{
				if (isWrapperEntry(name))
					continue;
				const std::wstring key = root + L"\\" + name;
				if (!registry.valueExists(key, clsidValue))
					continue;
				AsioTarget target;
				target.name = name;
				target.clsid = registry.readValue(key, clsidValue);
				target.description = registry.valueExists(key, descriptionValue) ? registry.readValue(key, descriptionValue) : name;
				// A driver whose CLSID is not a GUID cannot be loaded, and no
				// wrapper CLSID derives from it; it is not offered.
				GUID guid = {};
				if (parseGuid(target.clsid, guid))
					targets.push_back(std::move(target));
			}
			return targets;
		}

		std::wstring registeredEntryName(const IRegistry& registry, const std::wstring& wrapperClsid)
		{
			const std::wstring root = asioRoot(false);
			if (wrapperClsid.empty() || !registry.keyExists(root))
				return std::wstring();
			for (const std::wstring& name : registry.enumSubKeys(root))
				if (pointsAt(registry, root + L"\\" + name, wrapperClsid))
					return name;
			return std::wstring();
		}

		bool wrapperRegistered(const IRegistry& registry, const AsioTarget& target)
		{
			// By the CLSID the entry points at, not by its name: registerWrapper
			// numbers a name another driver already uses.
			return !registeredEntryName(registry, wrapperClsidFor(target.clsid)).empty();
		}

		std::wstring registerWrapper(IRegistry& registry, const AsioTarget& target,
			const std::wstring& dll64Path, const std::wstring& dll32Path, const std::wstring& previousName)
		{
			const std::wstring wrapperClsid = requireWrapperClsid(target);
			// Two endpoints can reduce to the same ASCII name ("Dinamik" and
			// its Cyrillic spelling on one device). An entry of that name that
			// points elsewhere is another driver's and is not taken over: this
			// one gets the next free number.
			auto available = [&](const std::wstring& name) {
				const std::wstring key = asioRoot(false) + L"\\" + name;
				return !registry.keyExists(key) || !registry.valueExists(key, clsidValue) || pointsAt(registry, key, wrapperClsid);
			};
			std::wstring entryName = entryNameFor(target.name);
			// A number given earlier stays while the entry is rewritten (an
			// option changed), even when the plain name has come free since.
			auto numberedName = [&](const std::wstring& name) {
				const std::wstring head = target.name + L" ";
				if (!isWrapperEntry(name) || !name.starts_with(head) || name.size() <= head.size() + wcslen(suffix))
					return false;
				const std::wstring number = name.substr(head.size(), name.size() - head.size() - wcslen(suffix));
				return number.find_first_not_of(L"0123456789") == std::wstring::npos;
			};
			const bool keepNumber = numberedName(previousName) && available(previousName);
			if (keepNumber)
				entryName = previousName;
			for (int number = 2; !keepNumber && number < 100 && !available(entryName); number++)
				entryName = entryNameFor(target.name + L" " + std::to_wstring(number));
			// Every number taken: writing would overwrite another driver's entry.
			if (!available(entryName))
				throw WideError(L"Every ASIO entry name for " + target.name + L" is taken by another driver");
			const std::wstring description = entryName.substr(0, entryName.size() - wcslen(suffix));
			for (int view = 0; view < 2; view++)
			{
				const bool wow = view == 1;
				const std::wstring& dll = wow ? dll32Path : dll64Path;
				if (dll.empty())
					continue;
				const std::wstring entryKey = asioRoot(wow) + L"\\" + entryName;
				registry.createKey(entryKey);
				registry.writeValue(entryKey, clsidValue, wrapperClsid);
				registry.writeValue(entryKey, descriptionValue,
					(entryName == entryNameFor(target.name) ? target.description : description) + suffix);
				ClsidRegistration::registerClsidTreeAt(registry, classesClsidRoot(wow), wrapperClsid, className, dll);
			}
			return entryName;
		}

		void unregisterWrapper(IRegistry& registry, const AsioTarget& target)
		{
			// registerWrapper refuses a target whose CLSID is not a GUID, so
			// nothing was ever written for one; an empty wrapper CLSID must
			// not reach the key paths below, where it would name the CLSID
			// root.
			const std::wstring wrapperClsid = wrapperClsidFor(target.clsid);
			if (wrapperClsid.empty())
				return;
			const std::wstring entryName = entryNameFor(target.name);
			for (int view = 0; view < 2; view++)
			{
				const bool wow = view == 1;
				// Every entry that points at this wrapper, whatever it is called.
				// The entry is named after the target, and an endpoint target's
				// name is the device's friendly name at install time: after the
				// user (or a driver update) renamed the device, the name derived
				// here no longer matched, and the old entry stayed in every DAW's
				// list pointing at a CLSID that was unregistered below (audit
				// #348 TD-08).
				const std::wstring root = asioRoot(wow);
				if (registry.keyExists(root))
				{
					for (const std::wstring& name : registry.enumSubKeys(root))
					{
						const std::wstring key = root + L"\\" + name;
						if (pointsAt(registry, key, wrapperClsid))
							registry.deleteKey(key);
					}
				}
				// The entry's own name goes too when nothing else claims it: a key
				// left without a CLSID. A key of that name pointing at another
				// CLSID is another endpoint's entry: two endpoint names can reduce to
				// the same ASCII name, and deleting it dropped that endpoint from
				// every DAW's list (#575).
				const std::wstring entryKey = root + L"\\" + entryName;
				if (registry.keyExists(entryKey) && !registry.valueExists(entryKey, clsidValue))
					registry.deleteKey(entryKey);
				const std::wstring classKey = classesClsidRoot(wow) + L"\\" + wrapperClsid;
				deleteKeyIfPresent(registry, classKey + L"\\InprocServer32");
				deleteKeyIfPresent(registry, classKey);
			}
		}

		std::wstring autoStartKey()
		{
			return engineHostAutoStartKeyPath;
		}

		std::wstring autoStartValueName()
		{
			return engineHostAutoStartValueName;
		}

		bool autoStartRegistered(const IRegistry& registry)
		{
			return registry.keyExists(engineHostAutoStartKeyPath)
				&& registry.valueExists(engineHostAutoStartKeyPath, engineHostAutoStartValueName);
		}

		void setAutoStart(IRegistry& registry, const std::wstring& hostExePath, bool wanted)
		{
			if (wanted)
			{
				if (!registry.keyExists(engineHostAutoStartKeyPath))
					registry.createKey(engineHostAutoStartKeyPath);
				registry.writeValue(engineHostAutoStartKeyPath, engineHostAutoStartValueName,
					HostLaunch::residentCommandLine(hostExePath));
			}
			else if (autoStartRegistered(registry))
			{
				registry.deleteValue(engineHostAutoStartKeyPath, engineHostAutoStartValueName);
			}
		}

		std::wstring wrapperDllPath(const std::wstring& installDirectory)
		{
			return installDirectory + L"\\EqualizerAPOAsio.dll";
		}

		std::wstring wrapper32DllPath(const std::wstring& installDirectory)
		{
			return installDirectory + L"\\x86\\EqualizerAPOAsio.dll";
		}

		bool wrapper32Shipped(const std::wstring& installDirectory)
		{
			if (installDirectory.empty())
				return false;
			const DWORD attributes = GetFileAttributesW(wrapper32DllPath(installDirectory).c_str());
			return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
		}
	}
}
