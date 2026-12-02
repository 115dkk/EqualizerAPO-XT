/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The choices the Device Selector offers for one ASIO entry, whichever
	kind of target stands behind it: an ASIO driver row (AsioAPOInfo) and an
	endpoint's "Use in ASIO apps" entry (DeviceAPOInfo) show the same five
	controls and write them into the same wrapper record fields
	(WrapperRecords::entryOptions and setEntryOptions). Kept apart from
	WrapperRecord.h so DeviceAPOInfo's install state can hold it without
	pulling in the stream vocabulary.
*/

#pragma once

#include <cstdint>

#include "asio/AsioConstants.h"

#define EAPO_ASIO_ENTRY_OPTION_FIELDS(X) \
	X(bool, synchronous, L"Mode", L"mode", false, options.mode, mode, mode, mode) \
	X(unsigned, deadlinePercent, L"DeadlinePercent", L"deadlinepercent", defaultDeadlinePercent, options.deadlinePercent, percentage, deadlinePercent, unsignedInteger) \
	X(bool, autoStart, L"AutoStart", nullptr, false, autoStart, boolean, unused, none) \
	X(bool, host32, L"Register32", nullptr, false, register32, boolean, unused, none) \
	X(bool, float64Samples, L"Float64Samples", L"float64", false, options.float64Samples, boolean, float64Samples, boolean) \
	X(bool, allowResampling, L"AllowResampling", L"resample", false, options.allowResampling, boolean, allowResampling, boolean)

namespace eapo::asio
{
	struct EntryOptions
	{
		// No extra buffer: the host is waited for inside the buffer switch,
		// and a missed deadline passes the buffer through unprocessed.
		// How much of the buffer period a synchronous switch waits: 25, 50 or 75.
		// Start the engine host at boot (one Run value for the machine).
		// Register the entry for 32-bit hosts too, when the x86 wrapper ships.
		// Report 64-bit float samples to the application on every channel; the
		// wrapper converts between them and the device's own sample type.
		// Keep the device at the rate it is set to and convert the application's
		// rate to it; equal rates are not converted.
#define EAPO_DECLARE_ENTRY_OPTION(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) \
		type member = defaultValue;
		EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_DECLARE_ENTRY_OPTION)
#undef EAPO_DECLARE_ENTRY_OPTION

		bool operator==(const EntryOptions&) const = default;
	};

	enum class EntryOptionFieldId : uint32_t
	{
#define EAPO_DECLARE_ENTRY_OPTION_ID(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) \
		member,
		EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_DECLARE_ENTRY_OPTION_ID)
#undef EAPO_DECLARE_ENTRY_OPTION_ID
	};

	struct EntryOptionField
	{
		EntryOptionFieldId id;
		const char* memberName;
		const wchar_t* registryValueName;
		const wchar_t* textKey;
		uint32_t defaultValue;
	};

	inline constexpr EntryOptionField entryOptionFields[] = {
#define EAPO_DECLARE_ENTRY_OPTION_FIELD(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) \
		{EntryOptionFieldId::member, #member, registryName, textKey, static_cast<uint32_t>(defaultValue)},
		EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_DECLARE_ENTRY_OPTION_FIELD)
#undef EAPO_DECLARE_ENTRY_OPTION_FIELD
	};

	inline uint32_t entryOptionValue(const EntryOptions& options, EntryOptionFieldId id) noexcept
	{
		switch (id)
		{
#define EAPO_READ_ENTRY_OPTION(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) \
		case EntryOptionFieldId::member: return static_cast<uint32_t>(options.member);
			EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_READ_ENTRY_OPTION)
#undef EAPO_READ_ENTRY_OPTION
		}
		return 0;
	}

	inline void setEntryOptionValue(EntryOptions& options, EntryOptionFieldId id, uint32_t value) noexcept
	{
		switch (id)
		{
#define EAPO_WRITE_ENTRY_OPTION(type, member, registryName, textKey, defaultValue, recordMember, recordKind, streamMember, textKind) \
		case EntryOptionFieldId::member: options.member = static_cast<type>(value); return;
			EAPO_ASIO_ENTRY_OPTION_FIELDS(EAPO_WRITE_ENTRY_OPTION)
#undef EAPO_WRITE_ENTRY_OPTION
		}
	}
}
