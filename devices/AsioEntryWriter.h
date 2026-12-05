/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "asio/AsioRegistration.h"
#include "asio/WrapperRecord.h"
#include "devices/DeviceException.h"
#include "devices/HostAutoStart.h"
#include "services/registry/RegistryPaths.h"

namespace AsioEntryWriter
{
enum class DirectoryRequirement { Optional, Required };

inline std::wstring installDirectory(const IRegistry& registry, DirectoryRequirement requirement)
{
	const std::wstring directory = installedDirectory(registry).value_or(std::wstring());
	if (directory.empty() && requirement == DirectoryRequirement::Required)
		throw DeviceException(L"The ASIO entry needs the InstallPath value under HKEY_LOCAL_MACHINE\\SOFTWARE\\EqualizerAPO");
	return directory;
}

inline bool readAndOverlayOptions(const IRegistry& registry, eapo::asio::WrapperRecord& record,
	const eapo::asio::EntryOptions& current, const eapo::asio::EntryOptions& selected)
{
	eapo::asio::WrapperRecord existing;
	const bool fresh = !eapo::asio::WrapperRecords::read(registry, record.wrapperClsid, existing);
	eapo::asio::EntryOptions options = selected;
	// Options this row changed win; the other direction's row, installed in
	// the same pass with an untouched selection, must not put them back.
	if (!fresh)
	{
		record = existing;
		options = eapo::asio::WrapperRecords::entryOptions(record);
		for (const eapo::asio::EntryOptionField& field : eapo::asio::entryOptionFields)
		{
			const uint32_t selectedValue = eapo::asio::entryOptionValue(selected, field.id);
			if (selectedValue != eapo::asio::entryOptionValue(current, field.id))
				eapo::asio::setEntryOptionValue(options, field.id, selectedValue);
		}
	}
	eapo::asio::WrapperRecords::setEntryOptions(record, options);
	return fresh;
}

// Returns the entry name written (AsioRegistration::registerWrapper).
// `previousName` is the entry's name from before a caller removed it; empty,
// the name registered now is used.
inline std::wstring writeEntry(IRegistry& registry, const eapo::asio::AsioTarget& target,
	const eapo::asio::WrapperRecord& record, const std::wstring& directory,
	const std::wstring& previousName = std::wstring())
{
	namespace registration = eapo::asio::AsioRegistration;
	eapo::asio::WrapperRecords::write(registry, record);
	// Rebuild the registration views without discarding the merged record.
	// registerWrapper alone does not remove an earlier 32-bit registration.
	// The name the entry had goes along, so a numbered entry keeps its number.
	const std::wstring keptName = previousName.empty()
		? registration::registeredEntryName(registry, record.wrapperClsid) : previousName;
	registration::unregisterWrapper(registry, target);
	const std::wstring entryName = registration::registerWrapper(registry, target, registration::wrapperDllPath(directory),
		record.register32 && registration::wrapper32Shipped(directory)
			? registration::wrapper32DllPath(directory) : std::wstring(), keptName);
	refreshHostAutoStart(registry, directory);
	return entryName;
}

// The caller clears only the direction it owns. Preserve any remaining one.
inline void removeEntry(IRegistry& registry, const eapo::asio::AsioTarget& target,
	const eapo::asio::WrapperRecord& record, const std::wstring& directory)
{
	if (record.options.processInput || record.options.processOutput)
		eapo::asio::WrapperRecords::write(registry, record);
	else
	{
		eapo::asio::WrapperRecords::remove(registry, record.wrapperClsid);
		eapo::asio::AsioRegistration::unregisterWrapper(registry, target);
	}
	refreshHostAutoStart(registry, directory);
}
}
