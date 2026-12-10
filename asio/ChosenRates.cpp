/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "asio/ChosenRates.h"

#include <cmath>
#include <utility>

#include "platform/windows/GuidText.h"
#include "services/registry/RegistryPaths.h"

namespace eapo::asio
{
	namespace
	{
		const wchar_t* const sampleRateValue = L"SampleRate";
		const wchar_t* const deviceRateValue = L"DeviceRate";

		// Rates are stored as whole hertz; a fractional or absurd rate is not
		// stored at all rather than rounded into another rate.
		bool storable(double rate)
		{
			return rate > 0.0 && rate <= 4294967295.0 && std::floor(rate) == rate;
		}
	}

	RegistryChosenRates::RegistryChosenRates(IRegistry& registry, std::wstring application)
		: registry_(registry), application_(std::move(application))
	{
	}

	std::wstring RegistryChosenRates::key(const GUID& entry, const std::wstring& application)
	{
		return std::wstring(USER_REGPATH) + L"\\ASIO Rates\\" + winutil::guidToString(entry) + L"\\" + application;
	}

	std::wstring RegistryChosenRates::currentApplication()
	{
		wchar_t image[MAX_PATH] = {};
		const DWORD length = GetModuleFileNameW(nullptr, image, MAX_PATH);
		if (length == 0 || length >= MAX_PATH)
			return {};
		const std::wstring path(image, length);
		const size_t slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? path : path.substr(slash + 1);
	}

	bool RegistryChosenRates::load(const GUID& entry, ChosenRate& chosen) const noexcept
	{
		if (application_.empty())
			return false;
		try
		{
			const std::wstring path = key(entry, application_);
			if (!registry_.keyExists(path) || !registry_.valueExists(path, sampleRateValue)
				|| !registry_.valueExists(path, deviceRateValue))
				return false;
			const unsigned long rate = registry_.readDWORDValue(path, sampleRateValue);
			const unsigned long deviceRate = registry_.readDWORDValue(path, deviceRateValue);
			if (rate == 0 || deviceRate == 0)
				return false;
			chosen = {static_cast<double>(rate), static_cast<double>(deviceRate)};
			return true;
		}
		catch (...)
		{
			// A value of another type, or a key the user cannot read: nothing
			// is carried over and the driver starts at the device rate.
			return false;
		}
	}

	void RegistryChosenRates::save(const GUID& entry, const ChosenRate& chosen) noexcept
	{
		if (application_.empty() || !storable(chosen.rate) || !storable(chosen.deviceRate))
			return;
		try
		{
			const std::wstring path = key(entry, application_);
			registry_.createKey(path);
			registry_.writeDWORDValue(path, sampleRateValue, static_cast<unsigned long>(chosen.rate));
			registry_.writeDWORDValue(path, deviceRateValue, static_cast<unsigned long>(chosen.deviceRate));
		}
		catch (...)
		{
		}
	}
}
