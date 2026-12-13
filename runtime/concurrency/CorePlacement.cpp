/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "CorePlacement.h"

#include <atomic>
#include <cstdint>

#ifdef _WIN32
namespace eapo::rt
{
	namespace
	{
		// Bit zero is the effective state; the remaining bits are a generation.
		std::atomic<uint64_t> generation{0};
		const platform::cpu::Topology* injectedTopology = nullptr;
		CorePlacement::TestHooks::Setter injectedSetter = nullptr;

		const platform::cpu::Topology& placementTopology() noexcept
		{
			return injectedTopology != nullptr ? *injectedTopology : platform::cpu::topology();
		}
	}

	void CorePlacement::setEfficiencyOnly(bool enabled) noexcept
	{
		const bool effective = enabled && placementTopology().hybrid;
		uint64_t previous = generation.load(std::memory_order_relaxed);
		while (!generation.compare_exchange_weak(previous,
			((previous & ~uint64_t(1)) + 2) | (effective ? 1 : 0),
			std::memory_order_release, std::memory_order_relaxed))
		{
		}
	}

	bool CorePlacement::efficiencyOnly() noexcept
	{
		return (generation.load(std::memory_order_relaxed) & 1) != 0;
	}

	void CorePlacement::applyToCurrentThread() noexcept
	{
		thread_local uint64_t applied = 0;
#ifdef _WIN32
		// What the thread was bound to before this option moved it, so turning
		// the option off puts the host's own choice back.
		thread_local GROUP_AFFINITY original = {};
		thread_local bool moved = false;
		// Binding a thread also moves its ideal processor into the mask, and
		// widening the affinity again leaves it there (measured 2026-12-13: the
		// ideal processor stayed on an efficiency core after the option was
		// turned off). So the ideal processor is put back with the affinity.
		thread_local PROCESSOR_NUMBER originalIdeal = {};
		thread_local bool idealKnown = false;
#endif
		const uint64_t wanted = generation.load(std::memory_order_relaxed);
		if (wanted == applied)
			return;
		std::atomic_thread_fence(std::memory_order_acquire);
		// The topology is read only when the option is on (and was read on the
		// configuration thread when it was turned on): with it off this runs in
		// a host's first audio callback and must not query the system there.
		const bool enabled = (wanted & 1) != 0;
		const unsigned long* data = enabled ? placementTopology().efficientCpuSetIds.data() : nullptr;
		const unsigned long count = enabled
			? static_cast<unsigned long>(placementTopology().efficientCpuSetIds.size()) : 0;
		bool success = true;
		if (injectedSetter != nullptr)
			success = injectedSetter(data, count);
#ifdef _WIN32
		else if (enabled)
		{
			// A thread affinity, not SetThreadSelectedCpuSets: Windows treats the
			// selected CPU sets as a preference, and with them only about a third
			// of the blocks ran on the efficiency cores (measured 2026-12-11).
			const auto& topology = placementTopology();
			GROUP_AFFINITY wantedAffinity = {};
			wantedAffinity.Group = topology.efficientGroup;
			wantedAffinity.Mask = static_cast<KAFFINITY>(topology.efficientMask);
			PROCESSOR_NUMBER ideal = {};
			const bool idealRead = !moved && GetThreadIdealProcessorEx(GetCurrentThread(), &ideal) != FALSE;
			GROUP_AFFINITY previous = {};
			success = wantedAffinity.Mask != 0
				&& SetThreadGroupAffinity(GetCurrentThread(), &wantedAffinity, &previous) != FALSE;
			if (success && !moved)
			{
				original = previous;
				originalIdeal = ideal;
				idealKnown = idealRead;
				moved = true;
			}
		}
		else if (moved)
		{
			success = SetThreadGroupAffinity(GetCurrentThread(), &original, nullptr) != FALSE;
			if (success)
			{
				if (idealKnown)
					SetThreadIdealProcessorEx(GetCurrentThread(), &originalIdeal, nullptr);
				moved = false;
			}
		}
#endif
		if (success)
			applied = wanted;
	}

	unsigned long long CorePlacement::changeCount() noexcept
	{
		return generation.load(std::memory_order_relaxed);
	}

	unsigned CorePlacement::workerCap(unsigned fallback) noexcept
	{
		if (!efficiencyOnly())
			return fallback;
		// The threads are bound to one processor group; count its efficient
		// processors, not those of every group.
		const auto& topology = placementTopology();
		unsigned count = topology.efficientLogicalCount;
		if (topology.efficientMask != 0)
		{
			count = 0;
			for (unsigned long long bits = topology.efficientMask; bits != 0; bits &= bits - 1)
				++count;
		}
		return count > 0 ? count - 1 : 0;
	}

	void CorePlacement::TestHooks::install(const platform::cpu::Topology* topology, Setter setter) noexcept
	{
		injectedTopology = topology;
		injectedSetter = setter;
		setEfficiencyOnly(false);
	}
}
#endif
