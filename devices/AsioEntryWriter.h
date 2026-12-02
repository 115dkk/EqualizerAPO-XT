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
	const auto directory = registry.valueExists(APP_REGPATH, installPathValueName)
		? registry.readValue(APP_REGPATH, installPathValueName) : std::wstring();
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
		if (selected.synchronous != current.synchronous)
			options.synchronous = selected.synchronous;
		if (selected.deadlinePercent != current.deadlinePercent)
			options.deadlinePercent = selected.deadlinePercent;
		if (selected.autoStart != current.autoStart)
			options.autoStart = selected.autoStart;
		if (selected.host32 != current.host32)
			options.host32 = selected.host32;
		if (selected.float64Samples != current.float64Samples)
			options.float64Samples = selected.float64Samples;
		if (selected.allowResampling != current.allowResampling)
			options.allowResampling = selected.allowResampling;
	}
	eapo::asio::WrapperRecords::setEntryOptions(record, options);
	return fresh;
}

inline void writeEntry(IRegistry& registry, const eapo::asio::AsioTarget& target,
	const eapo::asio::WrapperRecord& record, const std::wstring& directory)
{
	namespace registration = eapo::asio::AsioRegistration;
	eapo::asio::WrapperRecords::write(registry, record);
	// Rebuild the registration views without discarding the merged record.
	// registerWrapper alone does not remove an earlier 32-bit registration.
	registration::unregisterWrapper(registry, target);
	registration::registerWrapper(registry, target, registration::wrapperDllPath(directory),
		record.register32 && registration::wrapper32Shipped(directory)
			? registration::wrapper32DllPath(directory) : std::wstring());
	refreshHostAutoStart(registry, directory);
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
