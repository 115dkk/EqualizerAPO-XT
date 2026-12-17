/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <string>
#include "ProcessorPowerPolicy.h"

namespace eapo::power
{
	class ProcessorFloor
	{
	public:
		class Lease
		{
		public:
			Lease() noexcept = default;
			~Lease();
			Lease(Lease&& other) noexcept;
			Lease& operator=(Lease&& other) noexcept;
			Lease(const Lease&) = delete;
			Lease& operator=(const Lease&) = delete;
			static Lease acquire(CoreClass target);
			explicit operator bool() const noexcept { return held; }
		private:
			explicit Lease(bool held) noexcept : held(held) {}
			bool held = false;
		};

		static void noteBlock(uint64_t blockTicks, uint64_t budgetTicks) noexcept;

		struct TestHooks
		{
			using SchemeReader = std::optional<std::wstring> (*)() noexcept;
			// Requires no live leases. A fake policy never uses the real mutex or
			// power APIs. All methods still run on the manager's control thread.
			static bool install(IProcessorPowerPolicy* policy, const std::wstring& markerDirectory,
				SchemeReader schemeReader, bool ownershipAvailable = true, const std::wstring& testMutexName = {});
			static void step();
			static void setOwnershipAvailable(bool available);
			static bool reset();
		};
	};
}
