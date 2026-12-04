/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "runtime/ipc/TailBeacon.h"

#include <atomic>
#include <cstring>
#include <cwctype>
#include <sddl.h>

namespace eapo::ipc::tail
{
	namespace
	{
		constexpr std::uint32_t kMagic = 0x54504145; // EAPT on Windows (little endian)
		constexpr std::uint32_t kLayout = 1;
		// The engine beacon's rights (EngineBeacon.cpp): SYSTEM, LOCAL SERVICE
		// and admins receive full access; other authenticated users, among them
		// the engine host in the interactive session, may only query and map
		// for reading. 0x5 = SECTION_QUERY | SECTION_MAP_READ. OWNER RIGHTS
		// adds full access for whoever created the section, so a second writer
		// of the creator's account opens it too: audiodg's instances run as
		// LOCAL SERVICE and are covered either way, the unelevated unit tests
		// are not. Only services and admins may create Global names at all.
		constexpr wchar_t kSecurity[] = L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)(A;;GA;;;OW)(A;;0x5;;;AU)";
		constexpr std::uint64_t kReopenIntervalMs = 1000;
		static_assert(sizeof(Region) == 16 && offsetof(Region, lastAudibleMs) == 12);
		static_assert(std::atomic_ref<std::uint32_t>::is_always_lock_free);

		std::uint32_t load(const std::uint32_t& field) noexcept
		{
			return std::atomic_ref<const std::uint32_t>(field).load(std::memory_order_acquire);
		}
	}

	bool mappingNameFor(wchar_t (&out)[kMappingNameCapacity], const wchar_t* prefix, const wchar_t* endpointGuid) noexcept
	{
		out[0] = L'\0';
		if (prefix == nullptr || endpointGuid == nullptr || *endpointGuid == L'\0')
			return false;
		// _TRUNCATE reports a name that does not fit by returning -1 instead of
		// calling the invalid parameter handler, which would end audiodg.
		if (_snwprintf_s(out, kMappingNameCapacity, _TRUNCATE, L"%s%s", prefix, endpointGuid) <= 0)
		{
			out[0] = L'\0';
			return false;
		}
		// Only the GUID part is folded: the audio engine reports endpoint GUIDs
		// in upper case, the registry stores them in lower case.
		for (wchar_t* character = out + wcslen(prefix); *character != L'\0'; ++character)
			*character = static_cast<wchar_t>(std::towlower(*character));
		return true;
	}

	std::optional<Snapshot> decode(const void* bytes, std::size_t size) noexcept
	{
		if (bytes == nullptr || size < sizeof(Region))
			return std::nullopt;
		const auto* region = static_cast<const Region*>(bytes);
		if (load(region->magic) != kMagic || load(region->layout) != kLayout)
			return std::nullopt;
		return Snapshot{load(region->lastBlockMs), load(region->lastAudibleMs)};
	}

	Publication::Publication(const wchar_t* mappingName) noexcept
	{
		error_ = create(mappingName);
		if (error_ != ERROR_SUCCESS)
		{
			view_.reset();
			mapping_.reset();
		}
	}

	DWORD Publication::create(const wchar_t* mappingName) noexcept
	{
		if (mappingName == nullptr || *mappingName == L'\0')
			return ERROR_INVALID_NAME;
		winutil::UniqueLocalPtr<void> descriptor;
		if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kSecurity, SDDL_REVISION_1, descriptor.put(), nullptr))
			return GetLastError();
		SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor.get(), FALSE};
		mapping_.reset(CreateFileMappingW(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0, sizeof(Region), mappingName));
		if (!mapping_)
			return GetLastError();
		// ERROR_ALREADY_EXISTS is fine: another instance of the same endpoint
		// writes the same kind of times.
		view_.reset(MapViewOfFile(mapping_.get(), FILE_MAP_WRITE, 0, 0, sizeof(Region)));
		if (!view_)
			return GetLastError();
		auto* region = static_cast<Region*>(view_.get());
		const std::uint32_t now = nowMs();
		// Readers reject the section until magic is published, so the times
		// they see first are the creation time, not zero.
		std::atomic_ref<std::uint32_t>(region->layout).store(kLayout, std::memory_order_relaxed);
		std::atomic_ref<std::uint32_t>(region->lastBlockMs).store(now, std::memory_order_relaxed);
		std::atomic_ref<std::uint32_t>(region->lastAudibleMs).store(now, std::memory_order_relaxed);
		std::atomic_ref<std::uint32_t>(region->magic).store(kMagic, std::memory_order_release);
		return ERROR_SUCCESS;
	}

	void Publication::noteBlock(std::uint32_t now, bool isAudible) noexcept
	{
		if (!view_)
			return;
		auto* region = static_cast<Region*>(view_.get());
		if (isAudible)
			std::atomic_ref<std::uint32_t>(region->lastAudibleMs).store(now, std::memory_order_relaxed);
		std::atomic_ref<std::uint32_t>(region->lastBlockMs).store(now, std::memory_order_release);
	}

	Reader::Reader(const wchar_t* mappingName) noexcept
	{
		if (mappingName != nullptr)
			wcsncpy_s(name_, mappingName, _TRUNCATE);
	}

	bool Reader::open() noexcept
	{
		if (view_)
			return true;
		const std::uint64_t now = GetTickCount64();
		if (now < nextOpenTick_ || name_[0] == L'\0')
			return false;
		nextOpenTick_ = now + kReopenIntervalMs;
		mapping_.reset(OpenFileMappingW(FILE_MAP_READ, FALSE, name_));
		if (!mapping_)
			return false;
		view_.reset(MapViewOfFile(mapping_.get(), FILE_MAP_READ, 0, 0, sizeof(Region)));
		if (!view_)
		{
			mapping_.reset();
			return false;
		}
		return true;
	}

	std::optional<Snapshot> Reader::read() noexcept
	{
		if (!open())
			return std::nullopt;
		return decode(view_.get(), sizeof(Region));
	}
}
