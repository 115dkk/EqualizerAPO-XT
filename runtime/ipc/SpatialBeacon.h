/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <array>
#include <cstdint>

#ifdef _WIN32
#include "runtime/ipc/TailBeacon.h"
#endif

namespace eapo::spatial { class ObjectFeed; }

namespace eapo::ipc::spatial
{
	enum class State : uint32_t
	{
		Idle, Receiving, SystemPlays, OtherDevice, UnknownBuild, Unavailable
	};

	struct ObjectView
	{
		uint32_t stream;
		uint32_t identity;
		uint32_t type; // 1 for dynamic objects, otherwise an AudioObjectType mask.
		uint32_t flags;
		float x, y, z; // Rendered right, up, back. Zero if there is no direction.
		float gain;
		float peak; // Absolute peak before gain.
	};

	inline constexpr uint32_t maxObjects = 64;

	struct Snapshot
	{
		State state = State::Idle;
		uint32_t streams = 0; // Bound streams, including temporarily empty ones.
		uint32_t objectCount = 0;
		uint32_t totalObjects = 0; // Before the cap.
		uint64_t renderedBlocks = 0; // Periods mixed, even when several streams contributed.
		uint64_t systemBlocks = 0; // Unmarked blocks left to Windows.
		uint64_t formatMismatch = 0;
		uint64_t lostCleared = 0;
		uint64_t underruns = 0;
		uint64_t updateTicks = 0; // QueryPerformanceCounter.
		std::array<ObjectView, maxObjects> objects{};
	};

	Snapshot demoSnapshot(double seconds) noexcept;

	inline constexpr wchar_t kMappingPrefix[] = L"Global\\EqualizerAPO-XT.Spatial.";

#ifdef _WIN32
	using tail::kMappingNameCapacity;
	inline constexpr wchar_t kSecurity[] = L"D:P(A;;GA;;;SY)(A;;GA;;;LS)(A;;GA;;;BA)(A;;GA;;;OW)(A;;0x5;;;AU)";
	using tail::mappingNameFor;

	struct WriterSlot;

	// One publication per post-mix instance. The prefix override is for local
	// tests; both ends normally need only the brace-wrapped endpoint GUID.
	class Publication
	{
	public:
		explicit Publication(const wchar_t* endpointGuid, State initial = State::Idle,
			const wchar_t* prefix = kMappingPrefix) noexcept;
		~Publication();
		Publication(const Publication&) = delete;
		Publication& operator=(const Publication&) = delete;
		bool published() const noexcept {return slot_ != nullptr;}
		DWORD error() const noexcept {return error_;}
		const wchar_t* name() const noexcept {return name_;}

		// Read only after the last callback. Local diagnostics work even if
		// the section could not be created, without changing the wire layout.
		const Snapshot& summary() const noexcept {return current_;}
		float clearedPeak() const noexcept {return clearedPeak_;}
		uint64_t audibleMixed() const noexcept {return audibleMixed_;}

		// Control thread, before admitting the first audio block.
		void setState(State state) noexcept;
		// Single writer. The APO supplies its existing QPC reading.
		void noteBlock(const eapo::spatial::ObjectFeed& feed, uint64_t ticks, bool audibleOutput) noexcept;
		void write(const Snapshot& snapshot) noexcept;

	private:
		DWORD create(const wchar_t* name) noexcept;
		winutil::UniqueHandle mapping_;
		winutil::UniqueMappedView view_;
		WriterSlot* slot_ = nullptr;
		uint64_t sequence_ = 0;
		DWORD error_ = ERROR_SUCCESS;
		wchar_t name_[kMappingNameCapacity]{};
		Snapshot current_;
		float clearedPeak_ = 0;
		uint64_t audibleMixed_ = 0;
		unsigned receiving_ = 0, arriving_ = 0;
	};

	class Reader
	{
	public:
		explicit Reader(const wchar_t* endpointGuid, const wchar_t* prefix = kMappingPrefix) noexcept;
		bool read(Snapshot& out) const noexcept;

	private:
		wchar_t name_[kMappingNameCapacity]{};
	};
#else
	class Reader
	{
	public:
		explicit Reader(const wchar_t*, const wchar_t* = kMappingPrefix) noexcept {}
		bool read(Snapshot&) const noexcept {return false;}
	};
#endif
}
