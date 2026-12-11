/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "CpuTopology.h"

#include <algorithm>
#include <cstring>

namespace platform::cpu
{
	Topology topologyFrom(const std::vector<std::pair<unsigned long, unsigned char>>& cpuSets)
	{
		Topology result;
		if (cpuSets.empty())
			return result;
		const auto extremes = std::minmax_element(cpuSets.begin(), cpuSets.end(),
			[](const auto& left, const auto& right) { return left.second < right.second; });
		result.hybrid = extremes.first->second != extremes.second->second;
		if (result.hybrid)
		{
			for (const auto& entry : cpuSets)
				if (entry.second == extremes.first->second)
					result.efficientCpuSetIds.push_back(entry.first);
			result.efficientLogicalCount = static_cast<unsigned>(result.efficientCpuSetIds.size());
		}
		return result;
	}

#ifdef _WIN32
	Topology readTopology() noexcept
	{
		try
		{
			ULONG required = 0;
			if (GetSystemCpuSetInformation(nullptr, 0, &required, GetCurrentProcess(), 0)
				|| GetLastError() != ERROR_INSUFFICIENT_BUFFER || required == 0)
				return {};
			std::vector<unsigned char> bytes(required);
			if (!GetSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(bytes.data()),
				required, &required, GetCurrentProcess(), 0) || required > bytes.size())
				return {};
			std::vector<std::pair<unsigned long, unsigned char>> sets;
			struct Place { unsigned long id; unsigned short group; unsigned char index; };
			std::vector<Place> places;
			for (size_t offset = 0; offset < required;)
			{
				SYSTEM_CPU_SET_INFORMATION info{};
				constexpr size_t headerSize = sizeof(info.Size) + sizeof(info.Type);
				if (required - offset < headerSize)
					return {};
				std::memcpy(&info, bytes.data() + offset, headerSize);
				if (info.Size < headerSize || info.Size > required - offset)
					return {};
				if (info.Type == CpuSetInformation)
				{
					if (info.Size < sizeof(info))
						return {};
					std::memcpy(&info, bytes.data() + offset, sizeof(info));
					sets.emplace_back(info.CpuSet.Id, info.CpuSet.EfficiencyClass);
					places.push_back({info.CpuSet.Id, info.CpuSet.Group, info.CpuSet.LogicalProcessorIndex});
				}
				offset += info.Size;
			}
			Topology result = topologyFrom(sets);
			bool groupKnown = false;
			for (const Place& place : places)
			{
				if (std::find(result.efficientCpuSetIds.begin(), result.efficientCpuSetIds.end(), place.id)
					== result.efficientCpuSetIds.end())
					continue;
				if (!groupKnown)
				{
					result.efficientGroup = place.group;
					groupKnown = true;
				}
				if (place.group == result.efficientGroup && place.index < 64)
					result.efficientMask |= 1ull << place.index;
			}
			return result;
		}
		catch (...)
		{
			return {};
		}
	}

	const Topology& topology() noexcept
	{
		static const Topology value = readTopology();
		return value;
	}
#endif
}
