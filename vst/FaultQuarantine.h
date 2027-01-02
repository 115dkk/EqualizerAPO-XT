/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

class JudgedPath;

namespace vst
{
// audit #669 TD-90: a fault deliberately leaks the native instance. Retry
// only for a different module or state, or in a new host process.
class FaultKey
{
public:
	// audit #669 TD-90: rows sharing a queued module load supply their
	// own state without copying entire chunks onto the loader thread.
	struct State
	{
		State(const std::wstring& chunk, const std::unordered_map<std::wstring, float>& parameters);
		uint64_t hash;
	};
	FaultKey withState(State requested) const;
	FaultKey() = default;
	FaultKey(const JudgedPath& module, const std::wstring& chunk,
		const std::unordered_map<std::wstring, float>& parameters);
	bool empty() const { return path.empty(); }
	bool quarantined() const;
	void record() const noexcept;
	// For a module that died in its own load or unload code: no state was
	// involved, so no other state permits a retry.
	void recordModule() const noexcept;
	std::shared_ptr<std::atomic_bool> acquireProcessingFlag() const;
	void releaseProcessingFlag(std::shared_ptr<std::atomic_bool>& flag) const;
	bool operator<(const FaultKey& other) const;

private:
	FaultKey moduleOnly() const;

	std::wstring path;
	uint64_t size = 0;
	uint64_t lastWrite = 0;
	uint64_t state = 0;
};
}
