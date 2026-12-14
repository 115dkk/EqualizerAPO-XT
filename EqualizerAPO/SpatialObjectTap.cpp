/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from Native Spatial Pipe (modules/native-capture), Copyright 2026 BestGreed and
	Native Spatial Pipe contributors, used under the Apache License, Version 2.0.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "stdafx.h"
#include "SpatialObjectTap.h"
#include "spatial/ObjectCapture.h"
#include "spatial/ObjectFeed.h"

#if defined(_M_X64) && !defined(_M_ARM64EC)
#include <cwchar>
#include "platform/windows/GuardedRead.h"
#include "platform/windows/PointerSlotPatch.h"
#include "services/logging/Logging.h"
#endif

namespace eapo::spatial
{
	namespace
	{
		using State = SpatialObjectTap::State;

		const wchar_t* stateName(State value) noexcept
		{
			switch (value)
			{
			case State::Off: return L"Off";
			case State::Active: return L"Active";
			case State::NotAudioEngine: return L"NotAudioEngine";
			case State::UnknownBuild: return L"UnknownBuild";
			case State::PatchFailed: return L"PatchFailed";
			default: return L"Unsupported";
			}
		}

#if defined(_M_X64) && !defined(_M_ARM64EC)
		struct TapData
		{
			using Accessor = uintptr_t (*)(void*, void*, void*);

			TapData(const ObjectCaptureLayout& matched, uint8_t* base)
				: layout(matched), original(reinterpret_cast<Accessor>(base + layout.entryRva)),
				  capture(layout, reinterpret_cast<uintptr_t>(base), {}), feed(capture)
			{
			}

			void restore() noexcept
			{
				for (auto& patch : patches)
					patch.reset();
			}

			const ObjectCaptureLayout& layout;
			const Accessor original;
			ObjectCapture capture;
			ObjectFeed feed;
			std::array<winutil::PointerSlotPatch, ObjectCaptureLayout::maxEntrySlots> patches;
		};

		SRWLOCK lifecycle = SRWLOCK_INIT;
		unsigned references = 0;
		std::atomic<TapData*> data{nullptr};
		std::atomic<const void*> consumer{nullptr};
		// Active doubles as the gate. Use sequential consistency for the gate
		// and the count so closing it cannot miss an admitted producer.
		std::atomic<State> current{State::Off};
		std::atomic<unsigned> inFlight{0};
		static_assert(std::atomic<TapData*>::is_always_lock_free && std::atomic<State>::is_always_lock_free
			&& std::atomic<unsigned>::is_always_lock_free);

		static uintptr_t detour(void* a, void* b, void* c) noexcept
		{
			TapData* const tap = data.load();
			const uintptr_t result = tap->original(a, b, c);
			const DWORD saved = GetLastError();
			if (current.load() == State::Active)
			{
				inFlight.fetch_add(1);
				if (current.load() == State::Active)
					tap->capture.capture(a);
				inFlight.fetch_sub(1);
			}
			SetLastError(saved);
			return result;
		}

		State install(DWORD& error)
		{
			HMODULE image = GetModuleHandleW(nullptr);
			wchar_t path[MAX_PATH];
			const DWORD length = GetModuleFileNameW(image, path, MAX_PATH);
			if (!image || !length || length >= MAX_PATH)
				return State::NotAudioEngine;
			const auto* slash = std::wcsrchr(path, L'\\');
			if (_wcsicmp(slash ? slash + 1 : path, L"audiodg.exe") != 0)
				return State::NotAudioEngine;

			auto* base = reinterpret_cast<uint8_t*>(image);
			size_t size = 0;
			if (!winutil::guardedRead([&]
			{
				const auto dos = winutil::readAt<IMAGE_DOS_HEADER>(base);
				if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos)))
					return;
				const auto nt = winutil::readAt<IMAGE_NT_HEADERS64>(base + dos.e_lfanew);
				if (nt.Signature == IMAGE_NT_SIGNATURE && nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64
					&& nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC
					&& nt.OptionalHeader.SizeOfImage >= size_t(dos.e_lfanew) + sizeof(nt))
					size = nt.OptionalHeader.SizeOfImage;
			}) || !size)
				return State::UnknownBuild;

			const auto layouts = knownObjectCaptureLayouts();
			const auto match = std::find_if(layouts.begin(), layouts.end(), [=](const ObjectCaptureLayout& layout)
			{
				return matchesImage(layout, base, size);
			});
			if (match == layouts.end())
				return State::UnknownBuild;

			TapData* tap = data.load();
			if (!tap)
			{
				auto pending = std::make_unique<TapData>(*match, base);
				HMODULE module = nullptr;
				if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
					reinterpret_cast<LPCWSTR>(&detour), &module))
				{
					error = GetLastError();
					return State::PatchFailed;
				}
				// A thread can still hold the detour address after restore. Publish
				// once, before any patch, and never destroy under the loader lock.
				tap = pending.release();
				data.store(tap);
			}
			else
			{
				if (&tap->layout != &*match)
					return State::UnknownBuild;
				// A previous release may have timed out. Do not recycle live queues.
				error = ERROR_BUSY;
				if (inFlight.load())
					return State::PatchFailed;
				for (unsigned i = 0; i < tap->capture.maxStreams(); ++i)
					if (tap->capture.bound(i) && !tap->capture.release(i))
						return State::PatchFailed;
			}

			// A pinned capture survives release. Never inherit the old write opt-in
			// while the first new client is still reading its setting.
			tap->capture.setSilenceSource(false);
			for (uint32_t i = 0; i < match->entrySlotCount; ++i)
			{
				auto** slot = reinterpret_cast<void**>(base + match->entrySlotRva[i]);
				// A compare/exchange mismatch does not set last error.
				SetLastError(ERROR_INVALID_DATA);
				tap->patches[i] = winutil::patchPointerSlot(slot, base + match->entryRva, reinterpret_cast<void*>(&detour));
				if (!tap->patches[i])
				{
					error = GetLastError();
					tap->restore();
					return State::PatchFailed;
				}
			}
			return State::Active;
		}
#endif
	}

#if defined(_M_X64) && !defined(_M_ARM64EC)
	SpatialObjectTap::State SpatialObjectTap::acquire() noexcept
	{
		AcquireSRWLockExclusive(&lifecycle);
		SCOPE_EXIT { ReleaseSRWLockExclusive(&lifecycle); };
		if (references++ != 0)
			return state();

		DWORD error = ERROR_SUCCESS;
		State next = State::PatchFailed;
		try
		{
			next = install(error);
		}
		catch (const std::bad_alloc&)
		{
			error = ERROR_NOT_ENOUGH_MEMORY;
		}
		catch (...)
		{
			error = ERROR_INVALID_DATA;
		}
		current.store(next);
		try
		{
			if (next == State::Active)
				LogFStatic(L"SpatialObjectTap Active (entry RVA 0x%X)", data.load()->layout.entryRva);
			else if (next == State::PatchFailed)
				LogFStatic(L"SpatialObjectTap PatchFailed (Win32 error %lu)", error);
			else
				LogFStatic(L"SpatialObjectTap %s", stateName(next));
		}
		catch (...) {}
		return next;
	}

	void SpatialObjectTap::release() noexcept
	{
		AcquireSRWLockExclusive(&lifecycle);
		SCOPE_EXIT { ReleaseSRWLockExclusive(&lifecycle); };
		if (!references || --references != 0)
			return;
		if (current.exchange(State::Off) == State::Active)
		{
			data.load()->restore();
			const ULONGLONG start = GetTickCount64();
			while (inFlight.load() && GetTickCount64() - start < 2000)
				Sleep(1);
		}
		try
		{
			LogFStatic(L"SpatialObjectTap Off%s", inFlight.load() ? L" (timed out waiting for capture)" : L"");
		}
		catch (...) {}
	}

	SpatialObjectTap::State SpatialObjectTap::state() noexcept
	{
		return current.load();
	}

	ObjectCapture* SpatialObjectTap::capture() noexcept
	{
		return state() == State::Active ? &data.load()->capture : nullptr;
	}

	ObjectFeed* SpatialObjectTap::feed() noexcept
	{
		return state() == State::Active ? &data.load()->feed : nullptr;
	}

	bool SpatialObjectTap::claimConsumer(const void* owner) noexcept
	{
		ObjectFeed* const snapshot = feed();
		const void* empty = nullptr;
		if (!owner || !snapshot || !consumer.compare_exchange_strong(empty, owner))
			return false;
		snapshot->resetConsumer();
		return true;
	}

	void SpatialObjectTap::releaseConsumer(const void* owner) noexcept
	{
		consumer.compare_exchange_strong(owner, nullptr);
	}

	std::wstring SpatialObjectTap::describe()
	{
		std::wostringstream line;
		line << L"SpatialObjectTap " << stateName(state());
		if (const auto* source = capture())
		{
			const auto c = source->counters();
			line << L" captured=" << c.captured << L" notReady=" << c.notReady << L" invalid=" << c.invalid
				<< L" blockNotFound=" << c.blockNotFound << L" vtableMismatch=" << c.vtableMismatch
				<< L" noStreamSlot=" << c.noStreamSlot << L" busy=" << c.busy << L" full=" << c.full
				<< L" faults=" << c.faults << L" silenced=" << c.silenced << L" silenceFaults=" << c.silenceFaults;
		}
		if (const auto* snapshot = feed())
		{
			const auto c = snapshot->counters();
			line << L" advances=" << c.advances << L" exposed=" << c.exposed << L" underruns=" << c.underruns
				<< L" dropped=" << c.dropped << L" released=" << c.released;
		}
		return line.str();
	}
#else
	SpatialObjectTap::State SpatialObjectTap::acquire() noexcept { return State::Unsupported; }
	void SpatialObjectTap::release() noexcept {}
	SpatialObjectTap::State SpatialObjectTap::state() noexcept { return State::Unsupported; }
	ObjectCapture* SpatialObjectTap::capture() noexcept { return nullptr; }
	ObjectFeed* SpatialObjectTap::feed() noexcept { return nullptr; }
	bool SpatialObjectTap::claimConsumer(const void*) noexcept { return false; }
	void SpatialObjectTap::releaseConsumer(const void*) noexcept {}
	std::wstring SpatialObjectTap::describe() { return std::wstring(L"SpatialObjectTap ") + stateName(state()); }
#endif
}
