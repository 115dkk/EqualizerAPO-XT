/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "runtime/ipc/SendRingPosix.h"

#include <cstring>
#include <mutex>
#include <unordered_map>

#include "platform/AlignedAllocation.h"
#include "runtime/ipc/SendRing.h"

namespace eapo::ipc::send
{
namespace
{
std::mutex registryMutex;
std::unordered_map<std::wstring, std::weak_ptr<void>> registry;

std::shared_ptr<void> acquireRegion(const std::wstring& name)
{
	std::lock_guard lock(registryMutex);
	if (auto existing = registry[name].lock()) return existing;
	void* memory = platform::allocateAligned(regionBytes, 64);
	if (memory == nullptr) throw std::bad_alloc();
	std::memset(memory, 0, regionBytes);
	std::shared_ptr<void> created(memory, platform::freeAligned);
	registry[name] = created;
	return created;
}
}

SendRingPosix::SendRingPosix(const std::wstring& mappingObjectName, const std::wstring&)
	: region_(acquireRegion(mappingObjectName))
{
}

void SendRingPosix::touchAllPages() noexcept
{
	volatile unsigned char value = 0;
	auto* bytes = static_cast<volatile unsigned char*>(region_.get());
	for (size_t offset = 0; offset < regionBytes; offset += 4096) value ^= bytes[offset];
	(void)value;
}
}
