/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <utility>
#include <vector>

namespace platform::cpu
{
	struct Topology
	{
		bool hybrid = false;
		std::vector<unsigned long> efficientCpuSetIds;
		unsigned efficientLogicalCount = 0;
		// The same processors as a thread affinity: one processor group and the
		// bits of its efficient logical processors. A machine with more than 64
		// logical processors keeps its efficient cores in several groups; a
		// thread can only be bound within one, so this names the group of the
		// first efficient CPU set. Zero mask = unknown (tests, non-hybrid).
		unsigned short efficientGroup = 0;
		unsigned long long efficientMask = 0;
	};

#ifdef _WIN32
	Topology readTopology() noexcept;
	const Topology& topology() noexcept;
#else
	inline Topology readTopology() noexcept { return {}; }
	inline const Topology& topology() noexcept
	{
		static const Topology value;
		return value;
	}
#endif
	Topology topologyFrom(const std::vector<std::pair<unsigned long, unsigned char>>& cpuSets);
}
