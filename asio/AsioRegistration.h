/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The registry vocabulary that makes a target driver usable through the
	wrapper: one entry per target under HKLM\SOFTWARE\ASIO (the list every
	DAW reads), its CLSID's InprocServer32 pointing at the wrapper DLL, and
	the same pair in the WOW6432Node views for 32-bit hosts. The wrapper
	CLSID is derived from the target's, so nothing else has to remember the
	pairing. Everything goes through the registry port; the registry's
	64-bit view sees the WOW6432Node keys as ordinary keys, which is why no
	second port is needed.

	Trademark note: the entry name is the target's own name with an
	"(EQ APO XT)" suffix; the wrapper never puts "ASIO" into a product name.
*/

#pragma once

#include <string>
#include <vector>

#include "services/registry/IRegistry.h"

namespace eapo::asio
{
	struct AsioTarget
	{
		std::wstring name;          // the HKLM\SOFTWARE\ASIO subkey
		std::wstring clsid;         // {...}
		std::wstring description;   // the Description value, or the name
	};

	namespace AsioRegistration
	{
		std::wstring asioRoot(bool wow6432);
		std::wstring classesClsidRoot(bool wow6432);

		// The wrapper entry's name for a target, and whether a name is one.
		std::wstring entryNameFor(const std::wstring& targetName);
		bool isWrapperEntry(const std::wstring& entryName);

		// A CLSID for the wrapper entry, derived from the target's CLSID so
		// the same target always maps to the same wrapper. Empty when the
		// target's CLSID is not a braced GUID (a ProgID is not accepted).
		std::wstring wrapperClsidFor(const std::wstring& targetClsid);

		// A Windows audio endpoint as a target: the entry is named after the
		// device and the endpoint ("TOPPING USB DAC - Speakers"), its CLSID
		// is the endpoint GUID, so the wrapper CLSID derives from it the same
		// way it does for a driver. Backslashes cannot name a registry key
		// and become slashes. The name is printable ASCII: a localized name
		// is transliterated ("Eitr 2 - Dinamik"), and when nothing of it is
		// left the entry is "Endpoint" and the GUID's first group (#575).
		AsioTarget endpointTarget(const std::wstring& endpointGuid, const std::wstring& connectionName, const std::wstring& deviceName);
		// Every target driver registered in the 64-bit view, without the
		// wrapper's own entries. A subkey without a CLSID, or with one that
		// is not a braced GUID, is skipped.
		std::vector<AsioTarget> enumerateTargets(const IRegistry& registry);

		// Whether an entry under the 64-bit ASIO root points at the target's
		// wrapper CLSID, whatever the entry is called.
		bool wrapperRegistered(const IRegistry& registry, const AsioTarget& target);
		// The name of the entry under the 64-bit ASIO root that points at the
		// wrapper CLSID, or empty when there is none.
		std::wstring registeredEntryName(const IRegistry& registry, const std::wstring& wrapperClsid);

		// Writes the entry and the class tree in the 64-bit view, and again in
		// the WOW6432Node view when a 32-bit DLL path is given. Idempotent.
		// When another driver's entry already has the name, the name gets a
		// number ("... 2 (EQ APO XT)"). `previousName`, the entry's name before
		// it was unregistered, is kept when it is such a numbered name of the
		// same target and still free, so rewriting an entry does not rename it.
		// Returns the entry name written. Throws WideError, writing nothing,
		// when the target's CLSID is not a braced GUID, or when the name and
		// all its numbers up to 99 belong to other drivers.
		std::wstring registerWrapper(IRegistry& registry, const AsioTarget& target,
			const std::wstring& dll64Path, const std::wstring& dll32Path,
			const std::wstring& previousName = std::wstring());

		// Removes what registerWrapper wrote, in both views, ignoring what is
		// already absent. A target whose CLSID is not a GUID was never
		// registered, so nothing is touched for it.
		void unregisterWrapper(IRegistry& registry, const AsioTarget& target);

		// The engine host at logon: one Run value for the machine, present
		// while an enabled wrapper asks for it or a Send receiver needs it.
		// One resident host per session serves both reasons.
		std::wstring autoStartKey();
		std::wstring autoStartValueName();
		bool autoStartRegistered(const IRegistry& registry);
		void setAutoStart(IRegistry& registry, const std::wstring& hostExePath, bool wanted);

		// The files the product ships under its install directory: the 64-bit
		// wrapper beside the product, the 32-bit one under x86\ (absent from
		// ARM64 builds), and the engine host.
		std::wstring wrapperDllPath(const std::wstring& installDirectory);
		std::wstring wrapper32DllPath(const std::wstring& installDirectory);
		bool wrapper32Shipped(const std::wstring& installDirectory);
	}
}
