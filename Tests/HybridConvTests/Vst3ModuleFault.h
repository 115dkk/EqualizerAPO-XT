/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdio>
#include <stdexcept>
#include <string>
#include <windows.h>
#include <psapi.h>
#include "../TestHarness.h"
#include "../TestVst3Plugin/TestVst3Protocol.h"
#include "../Vst3Bundle.h"
#include "platform/windows/Win32Resource.h"
#include "platform/windows/WindowsPath.h"

namespace test
{
template<class Load>
void checkModuleQuarantine(Harness& harness, const std::wstring& prefix, const Load& load)
{
	const auto privateBytes = [&] {
		PROCESS_MEMORY_COUNTERS_EX counters{};
		harness.require(GetProcessMemoryInfo(GetCurrentProcess(),
			reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)) != FALSE,
			"process counters are available");
		return counters.PrivateUsage;
	};
	for (const wchar_t* mode : {testvst3::mode::rejectInit,
#ifndef __SANITIZE_ADDRESS__
		testvst3::mode::faultCountClasses,
#endif
		testvst3::mode::throwCountClasses})
	{
		const auto bundle = prepareVst3Bundle(pathutil::exeDirectory(), L"TestVst3PluginModule.vst3",
			(prefix + mode).c_str(), mode);
		harness.require(!bundle.empty(), "module initialization bundle is assembled");
		// Keep the counter alive across the host's FreeLibrary on each failure.
		winutil::UniqueModule module(LoadLibraryW(vst3BundleModulePath(bundle, mode).c_str()));
		harness.require(static_cast<bool>(module), "the fixture module is pinned");
		const auto attempts = reinterpret_cast<int (*)()>(GetProcAddress(module.get(), "GetModuleInitAttempts"));
		harness.require(attempts != nullptr, "the fixture counts InitDll calls");
		const bool refused = mode == testvst3::mode::rejectInit;
		const int loads = mode == testvst3::mode::faultCountClasses ? 50 : 2;
		const auto before = privateBytes();
		bool escaped = false;
		for (int i = 0; i < loads; ++i)
		{
			try { load(bundle); }
			catch (const std::runtime_error&) { escaped = true; }
		}
		const auto after = privateBytes();
		harness.expectFalse(escaped, "the module exception escaped the host");
		std::printf("VST module loads=%d private=%zu -> %zu attempts=%d\n", loads, before, after, attempts());
		harness.expectEqual(attempts(), refused ? 2 : 1, "only a refusal permits another module initialization");
		harness.expectTrue(after < before + 12 * 1024 * 1024, "module retries grow private bytes by less than 12 MiB");
		if (!refused)
			harness.expectTrue(GetFileAttributesW((vst3BundleModulePath(bundle, mode) + L".exit").c_str())
				== INVALID_FILE_ATTRIBUTES, "the host never calls ExitDll after a module fault");
	}
}
}
