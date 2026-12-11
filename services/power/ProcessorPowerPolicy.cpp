/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include <atomic>
#ifdef _WIN32
#include <powrprof.h>
#include "platform/windows/Win32Resource.h"
#include "services/logging/Logging.h"
#pragma comment(lib, "PowrProf.lib")
#pragma comment(lib, "Ole32.lib")
#endif
#include "ProcessorPowerPolicy.h"

namespace eapo::power
{
	namespace
	{
#ifdef _WIN32
		constexpr GUID processorSubgroup =
			{0x54533251, 0x82be, 0x4824, {0x96, 0xc1, 0x47, 0xb6, 0x0b, 0x74, 0x0d, 0x00}};
		constexpr GUID minimum0 =
			{0x893dee8e, 0x2bef, 0x41e0, {0x89, 0xc6, 0xb5, 0x5d, 0x09, 0x29, 0x96, 0x4c}};
		constexpr GUID minimum1 =
			{0x893dee8e, 0x2bef, 0x41e0, {0x89, 0xc6, 0xb5, 0x5d, 0x09, 0x29, 0x96, 0x4d}};

		const GUID* setting(CoreClass target) noexcept
		{
			return target == CoreClass::Performance ? &minimum1 : &minimum0;
		}
#endif
		class SystemPolicy final : public IProcessorPowerPolicy
		{
#ifdef _WIN32
			std::atomic<DWORD> loggedWriteError{ERROR_SUCCESS};
#endif

		public:
			bool onMains() noexcept override
			{
#ifdef _WIN32
				SYSTEM_POWER_STATUS status{};
				return GetSystemPowerStatus(&status) != FALSE && status.ACLineStatus != 0;
#else
				return false;
#endif
			}

			std::optional<unsigned> read(const std::wstring& scheme, CoreClass target) noexcept override
			{
#ifdef _WIN32
				GUID schemeGuid{};
				DWORD value = 0;
				if (SUCCEEDED(IIDFromString(scheme.c_str(), &schemeGuid))
					&& PowerReadACValueIndex(nullptr, &schemeGuid, &processorSubgroup, setting(target), &value) == ERROR_SUCCESS
					&& value <= 100)
					return static_cast<unsigned>(value);
#else
				(void)scheme;
				(void)target;
#endif
				return std::nullopt;
			}

			bool write(const std::wstring& scheme, CoreClass target, unsigned percent) noexcept override
			{
#ifdef _WIN32
				GUID schemeGuid{};
				if (percent > 100 || FAILED(IIDFromString(scheme.c_str(), &schemeGuid)))
					return false;
				if (PowerWriteACValueIndex(nullptr, &schemeGuid, &processorSubgroup, setting(target), percent) != ERROR_SUCCESS)
					return false;
				winutil::UniqueLocalPtr<GUID> activeScheme;
				if (PowerGetActiveScheme(nullptr, activeScheme.put()) != ERROR_SUCCESS || !activeScheme)
					return false;
				// Restoring an inactive scheme must not select it as the active one.
				return !IsEqualGUID(schemeGuid, *activeScheme.get())
					|| PowerSetActiveScheme(nullptr, &schemeGuid) == ERROR_SUCCESS;
#else
				(void)scheme;
				(void)target;
				(void)percent;
				return false;
#endif
			}

			bool schemeExists(const std::wstring& scheme) noexcept override
			{
#ifdef _WIN32
				GUID wanted{};
				if (FAILED(IIDFromString(scheme.c_str(), &wanted)))
					return false;
				for (ULONG index = 0;; ++index)
				{
					GUID found{};
					DWORD size = sizeof(found);
					const DWORD result = PowerEnumerate(nullptr, nullptr, nullptr, ACCESS_SCHEME, index,
						reinterpret_cast<UCHAR*>(&found), &size);
					if (result == ERROR_NO_MORE_ITEMS)
						return false;
					// Any other failure leaves the question open: say it exists, so
					// nothing is discarded on a guess.
					if (result != ERROR_SUCCESS)
						return true;
					if (IsEqualGUID(found, wanted))
						return true;
				}
#else
				(void)scheme;
				return false;
#endif
			}

			bool writable(const std::wstring& scheme, CoreClass target) noexcept override
			{
#ifdef _WIN32
				GUID schemeGuid{};
				DWORD value = 0;
				if (FAILED(IIDFromString(scheme.c_str(), &schemeGuid))
					|| PowerReadACValueIndex(nullptr, &schemeGuid, &processorSubgroup, setting(target), &value) != ERROR_SUCCESS)
					return false;
				const DWORD written = PowerWriteACValueIndex(nullptr, &schemeGuid, &processorSubgroup, setting(target), value);
				if (written != ERROR_SUCCESS)
				{
					// The manager asks again every control window while audio
					// plays: one line per error, not one per window.
					if (loggedWriteError.exchange(written, std::memory_order_relaxed) != written)
						LogF(L"Processor minimum: writing the power plan failed with error %lu", written);
					return false;
				}
				// Activating the active scheme again applies whatever it stores: an
				// earlier run may have stored a value without getting it applied.
				winutil::UniqueLocalPtr<GUID> activeScheme;
				if (PowerGetActiveScheme(nullptr, activeScheme.put()) == ERROR_SUCCESS && activeScheme
					&& IsEqualGUID(schemeGuid, *activeScheme.get()))
					PowerSetActiveScheme(nullptr, &schemeGuid);
				return true;
#else
				(void)scheme;
				(void)target;
				return false;
#endif
			}
		};
	}

	IProcessorPowerPolicy& systemProcessorPowerPolicy() noexcept
	{
		static SystemPolicy policy;
		return policy;
	}

	std::optional<std::wstring> activeProcessorPowerScheme() noexcept
	{
#ifdef _WIN32
		try
		{
			winutil::UniqueLocalPtr<GUID> scheme;
			wchar_t text[40]{};
			if (PowerGetActiveScheme(nullptr, scheme.put()) == ERROR_SUCCESS && scheme
				&& StringFromGUID2(*scheme.get(), text, 40) != 0)
				return std::wstring(text);
		}
		catch (...)
		{
		}
#endif
		return std::nullopt;
	}
}
