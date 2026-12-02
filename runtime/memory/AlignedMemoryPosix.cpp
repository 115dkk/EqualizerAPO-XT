/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "runtime/memory/AlignedMemory.h"

#include <atomic>
#include <limits>

#include "platform/AlignedAllocation.h"
#include "services/logging/Logging.h"

namespace
{
constexpr size_t allocationFailureDisabled = (std::numeric_limits<size_t>::max)();
std::atomic<size_t> allocationFailureCountdown{allocationFailureDisabled};
std::atomic<size_t> successfulAllocationCount{0};
std::atomic<size_t> completedFreeCount{0};
}

void* AlignedMemory::alloc(size_t size)
{
	size_t remaining = allocationFailureCountdown.load(std::memory_order_relaxed);
	while (remaining != allocationFailureDisabled)
	{
		if (remaining == 0)
		{
			LogFStatic(L"Injected allocation failure for %zu bytes.", size);
			return nullptr;
		}
		if (allocationFailureCountdown.compare_exchange_weak(
			remaining, remaining - 1, std::memory_order_relaxed, std::memory_order_relaxed))
			break;
	}

	void* memory = platform::allocateAligned(size, 16);
	if (memory == nullptr)
	{
		LogFStatic(L"Allocation of %zu bytes failed.", size);
		return nullptr;
	}
	successfulAllocationCount.fetch_add(1, std::memory_order_relaxed);
	return memory;
}

void AlignedMemory::failAllocationAfterForTesting(size_t successfulAllocations) noexcept
{
	allocationFailureCountdown.store(successfulAllocations, std::memory_order_relaxed);
}

void AlignedMemory::resetAllocationFailureForTesting() noexcept
{
	allocationFailureCountdown.store(allocationFailureDisabled, std::memory_order_relaxed);
}

size_t AlignedMemory::allocationCountForTesting() noexcept
{
	return successfulAllocationCount.load(std::memory_order_relaxed);
}

size_t AlignedMemory::freeCountForTesting() noexcept
{
	return completedFreeCount.load(std::memory_order_relaxed);
}

void AlignedMemory::resetAllocationCountsForTesting() noexcept
{
	successfulAllocationCount.store(0, std::memory_order_relaxed);
	completedFreeCount.store(0, std::memory_order_relaxed);
}

void AlignedMemory::free(void* pointer)
{
	if (pointer != nullptr)
		completedFreeCount.fetch_add(1, std::memory_order_relaxed);
	platform::freeAligned(pointer);
}
