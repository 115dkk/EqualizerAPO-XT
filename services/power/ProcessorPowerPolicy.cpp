/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#ifdef _WIN32
#include <powrprof.h>
#include "platform/windows/Win32Resource.h"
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

			std::optional<unsigned> read(CoreClass target) noexcept override
			{
#ifdef _WIN32
				winutil::UniqueLocalPtr<GUID> scheme;
				DWORD value = 0;
				if (PowerGetActiveScheme(nullptr, scheme.put()) == ERROR_SUCCESS && scheme
					&& PowerReadACValueIndex(nullptr, scheme.get(), &processorSubgroup, setting(target), &value) == ERROR_SUCCESS
					&& value <= 100)
					return static_cast<unsigned>(value);
#else
				(void)target;
#endif
				return std::nullopt;
			}

			bool write(CoreClass target, unsigned percent) noexcept override
			{
#ifdef _WIN32
				winutil::UniqueLocalPtr<GUID> scheme;
				if (percent > 100 || PowerGetActiveScheme(nullptr, scheme.put()) != ERROR_SUCCESS || !scheme)
					return false;
				return PowerWriteACValueIndex(nullptr, scheme.get(), &processorSubgroup, setting(target), percent) == ERROR_SUCCESS
					&& PowerSetActiveScheme(nullptr, scheme.get()) == ERROR_SUCCESS;
#else
				(void)target;
				(void)percent;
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
