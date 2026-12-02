/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "platform/PlatformTypes.h"

class ConfigWatcher
{
public:
	struct Snapshot
	{
		std::wstring directory;
		std::vector<std::wstring> registryKeys;
		std::vector<std::wstring> eventNames;
	};

	using SnapshotProvider = std::function<Snapshot()>;
	using ChangeCallback = std::function<bool()>;

	ConfigWatcher(HANDLE shutdownEvent,
		SnapshotProvider snapshotProvider,
		ChangeCallback changeCallback,
		DWORD retryIntervalMilliseconds = 1000);

	void run();

private:
	HANDLE shutdownEvent;
	SnapshotProvider snapshotProvider;
	ChangeCallback changeCallback;
	DWORD retryIntervalMilliseconds;
};
