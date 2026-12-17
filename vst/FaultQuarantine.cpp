/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "FaultQuarantine.h"

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <set>
#include <span>
#include <string_view>
#include <tuple>
#include <vector>
#include "services/security/ConfigFileReference.h"

namespace vst
{
namespace
{
struct Quarantine
{
	std::mutex mutex;
	std::set<FaultKey> keys;
};

Quarantine& quarantine()
{
	static Quarantine value;
	return value;
}

uint64_t hashState(const std::wstring& chunk, const std::unordered_map<std::wstring, float>& parameters)
{
	// FNV-1a over length-prefixed strings and the requested float values.
	// The iteration order of an unordered_map is not part of the state.
	uint64_t hash = 14695981039346656037ULL;
	const auto append = [&](auto values) {
		for (const auto byte : std::as_bytes(values))
		{
			hash ^= static_cast<uint64_t>(byte);
			hash *= 1099511628211ULL;
		}
	};
	const auto appendString = [&](std::wstring_view text) {
		const size_t length = text.size();
		append(std::span(&length, 1));
		append(std::span(text));
	};
	appendString(chunk);
	std::vector<std::pair<std::wstring_view, float>> ordered(parameters.begin(), parameters.end());
	std::sort(ordered.begin(), ordered.end());
	for (const auto& [name, value] : ordered)
	{
		appendString(name);
		append(std::span(&value, 1));
	}
	return hash;
}
}

FaultKey::FaultKey(const JudgedPath& module, const std::wstring& chunk,
	const std::unordered_map<std::wstring, float>& parameters)
	: path(std::filesystem::path(module.path()).lexically_normal().wstring()), state(hashState(chunk, parameters))
{
	// Use the judged leaf, including the actual binary inside a VST3 bundle.
	BY_HANDLE_FILE_INFORMATION info{};
	if (const HANDLE file = module.leaf(); file && GetFileInformationByHandle(file, &info))
	{
		size = (static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
		lastWrite = (static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime) << 32)
			| info.ftLastWriteTime.dwLowDateTime;
	}
}

bool FaultKey::operator<(const FaultKey& other) const
{
	const int order = CompareStringOrdinal(path.c_str(), -1, other.path.c_str(), -1, TRUE);
	if (order != CSTR_EQUAL)
		return order == CSTR_LESS_THAN;
	return std::tie(size, lastWrite, state) < std::tie(other.size, other.lastWrite, other.state);
}

bool FaultKey::quarantined() const
{
	auto& cache = quarantine();
	std::lock_guard lock(cache.mutex);
	return cache.keys.contains(*this);
}

void FaultKey::record() const noexcept
{
	if (empty())
		return;
	try
	{
		auto& cache = quarantine();
		std::lock_guard lock(cache.mutex);
		cache.keys.insert(*this);
	}
	catch (...)
	{
		// Teardown must still abandon the instance if the cache cannot grow.
	}
}
}
