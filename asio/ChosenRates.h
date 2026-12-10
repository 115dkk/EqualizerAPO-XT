/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The rate an application chose for a resampling entry, kept for its next
	run (#575): HKCU\SOFTWARE\EqualizerAPO\ASIO Rates\{wrapperClsid}\<program>,
	with the values SampleRate and DeviceRate. The user's hive, because the
	wrapper runs inside the application without elevation; one key per
	program, because each program's choice is its own. Read and written
	through the registry port so a fake registry pins the spelling.
*/

#pragma once

#include <string>

#include "asio/ApplicationRates.h"
#include "services/registry/IRegistry.h"

namespace eapo::asio
{
	class RegistryChosenRates final : public IChosenRateStore
	{
	public:
		// `application` names the program, normally its file name. Empty
		// keeps nothing.
		RegistryChosenRates(IRegistry& registry, std::wstring application);

		bool load(const GUID& entry, ChosenRate& chosen) const noexcept override;
		void save(const GUID& entry, const ChosenRate& chosen) noexcept override;

		// HKEY_CURRENT_USER\SOFTWARE\EqualizerAPO\ASIO Rates\{entry}\<application>
		static std::wstring key(const GUID& entry, const std::wstring& application);
		// The file name of this process's program; empty when it is unknown.
		static std::wstring currentApplication();

	private:
		IRegistry& registry_;
		std::wstring application_;
	};
}
