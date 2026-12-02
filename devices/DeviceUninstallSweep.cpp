/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "devices/DeviceUninstallSweep.h"

#include "devices/AbstractAPOInfo.h"
#include "devices/DeviceEnumeration.h"
#include "runtime/errors/WideError.h"
#include "services/logging/TaggedLogger.h"

namespace
{
// Keep the original tag so the install log reads as before.
constexpr logging::TaggedLogger logLine(L"ApoRegistration");
}

namespace DeviceUninstallSweep
{
bool run(const ErrorSink& errorSink, IRegistry& registry, const EndpointProbe& probe)
{
	bool result = true;
	unsigned removedItems = 0;
	unsigned failures = 0;
	auto report = [&](const std::wstring& message) {
		++failures;
		if (errorSink)
			errorSink(message);
		result = false;
	};
	// Enumeration reports unreadable entries; each uninstall still has its own
	// guard so a failed operation does not stop the sweep (audit #467 TD-34).
	auto guarded = [&](const std::wstring& what, const auto& step) {
		try
		{
			step();
		}
		catch (const WideError& e)
		{
			report(what.empty() ? e.getMessage() : what + L": " + e.getMessage());
		}
	};
	auto uninstallInfo = [&](const std::wstring& what, AbstractAPOInfo& info) {
		guarded(what, [&] {
			if (info.isInstalled())
			{
				info.uninstall();
				++removedItems;
				logLine(L"INFO", L"Uninstall sweep removed APO from %s", what.c_str());
			}
		});
	};

	for (int inputPass = 0; inputPass <= 1; inputPass++)
	{
		const bool input = inputPass == 1;
		const auto enumeration = DeviceEnumeration::enumerate(input, registry, probe,
			DeviceEnumeration::Unreadable::ReportFailure, DeviceEnumeration::Purpose::Cleanup);
		for (const auto& failure : enumeration.failures)
			report(failure);
		for (const auto& info : enumeration.infos)
		{
			const std::wstring label = info->kind() == AbstractAPOInfo::Kind::Endpoint ? info->getDeviceGuid()
				: info->kind() == AbstractAPOInfo::Kind::Voicemeeter ? L"Voicemeeter" : L"ASIO";
			uninstallInfo(label, *info);
		}
	}
	logLine(L"INFO", L"Uninstall sweep removed %u item(s); %u failure(s)", removedItems, failures);
	return result;
}
}
