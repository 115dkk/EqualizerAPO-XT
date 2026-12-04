/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "platform/windows/Win32Resource.h"

// How long a playback endpoint's delayed sound and tails still ring.
//
// Windows calls an endpoint's post-mix APO only while some stream plays
// there. When the last application stops, the audio engine stops calling
// the APO and a reverb tail is cut off, although "Allow silent buffer
// modification" promises that delayed sound plays out. The engine host keeps
// a silent stream open on such an endpoint while applications play and until
// the tail has died away (EqualizerAPOHost/Keepalive.cpp); this section is how
// the post-mix APO tells it when the output last carried sound.
namespace eapo::ipc::tail
{
	// One section per playback endpoint, named prefix + the endpoint GUID in
	// lower case with braces, the way the Child APOs subkeys are spelled.
	inline constexpr wchar_t kMappingPrefix[] = L"Global\\EqualizerAPO-XT.Tail.";
	inline constexpr std::size_t kMappingNameCapacity = 128;
	// False when the name does not fit or the GUID is empty; out is then an
	// empty string.
	bool mappingNameFor(wchar_t (&out)[kMappingNameCapacity], const wchar_t* prefix, const wchar_t* endpointGuid) noexcept;

	// Permanent cross-version wire layout. Do not reorder or extend layout 1.
	// The times are GetTickCount64() truncated to 32 bits: milliseconds that
	// wrap after 49.7 days, compared by unsigned subtraction. Each field is
	// written and read as one aligned 32-bit atomic, which also works on the
	// reader's read-only view.
	struct Region
	{
		std::uint32_t magic; // 'EAPT', published last
		std::uint32_t layout; // 1
		std::uint32_t lastBlockMs; // the latest block the APO processed
		std::uint32_t lastAudibleMs; // the latest block whose output was audible
	};

	struct Snapshot
	{
		std::uint32_t lastBlockMs = 0;
		std::uint32_t lastAudibleMs = 0;
	};

	// Output below this peak counts as quiet: -120 dBFS, below what any
	// listening level makes audible, and reached by a convolution tail well
	// before its last sample.
	inline constexpr double kAudibleLevel = 1e-6;

	template<typename SampleT>
	bool audible(const SampleT* samples, std::size_t count) noexcept
	{
		const SampleT level = static_cast<SampleT>(kAudibleLevel);
		for (std::size_t i = 0; i < count; i++)
		{
			if (std::abs(samples[i]) > level)
				return true;
		}
		return false;
	}

	inline std::uint32_t nowMs() noexcept
	{
		return static_cast<std::uint32_t>(GetTickCount64());
	}

	std::optional<Snapshot> decode(const void* bytes, std::size_t size) noexcept;

	// The writer, held by the post-mix APO instance of a playback endpoint
	// that allows silent buffer modification. Opens the section when another
	// instance (a pipeline being rebuilt, a second audiodg) already created
	// it; every writer stores the same kind of times.
	class Publication
	{
	public:
		explicit Publication(const wchar_t* mappingName) noexcept;
		Publication(const Publication&) = delete;
		Publication& operator=(const Publication&) = delete;

		bool published() const noexcept { return static_cast<bool>(view_); }
		DWORD error() const noexcept { return error_; }

		// Real-time safe: one or two atomic stores, no system call.
		void noteBlock(std::uint32_t nowMs, bool audible) noexcept;

	private:
		DWORD create(const wchar_t* mappingName) noexcept;
		winutil::UniqueHandle mapping_;
		winutil::UniqueMappedView view_;
		DWORD error_ = ERROR_SUCCESS;
	};

	// The reader, in the engine host. A section that does not exist yet (no
	// APO instance on the endpoint, or one that does not allow silent buffer
	// modification) reads as nothing; read() tries to open it again at most
	// once a second.
	class Reader
	{
	public:
		explicit Reader(const wchar_t* mappingName) noexcept;
		Reader(const Reader&) = delete;
		Reader& operator=(const Reader&) = delete;

		std::optional<Snapshot> read() noexcept;

	private:
		bool open() noexcept;
		wchar_t name_[kMappingNameCapacity] = {};
		winutil::UniqueHandle mapping_;
		winutil::UniqueMappedView view_;
		std::uint64_t nextOpenTick_ = 0;
	};
}
