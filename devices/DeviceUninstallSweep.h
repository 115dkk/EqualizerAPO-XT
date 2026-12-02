/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <string>

#include "devices/EndpointProbe.h"
#include "services/registry/IRegistry.h"

namespace DeviceUninstallSweep
{
	using ErrorSink = std::function<void(const std::wstring&)>;
	// The default endpoint (render or capture) the device sweep hands to each
	// endpoint's load(). The system probe asks COM; tests supply a probe
	// with fixed answers so the sweep runs on a fake registry.
	// Removes the APO from every endpoint, Voicemeeter strip and ASIO entry.
	// A failure on one item (an endpoint whose values cannot be read, an
	// enumeration that throws) is reported through errorSink and the sweep
	// goes on with the rest. It never lets a RegistryError or DeviceException
	// escape (audit #348 TD-02: one unreadable endpoint used to abort the whole
	// uninstall hook with AudioSrv still stopped).
	// True when every item was cleaned.
	bool run(const ErrorSink& errorSink, IRegistry& registry = systemRegistry(),
		const EndpointProbe& probe = systemEndpointProbe());
}
