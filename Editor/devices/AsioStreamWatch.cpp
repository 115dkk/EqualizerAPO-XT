/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "AsioStreamWatch.h"

#include "asio/StreamFacts.h"
#include "platform/windows/Win32Error.h"
#include "services/logging/Logging.h"
#include "services/registry/WindowsRegistry.h"

namespace
{
// One stream is five values written one after another.
constexpr int kSettleMs = 200;
}

AsioStreamWatch::AsioStreamWatch(QObject* parent)
	: QObject(parent), event(false, false)
{
	settle.setSingleShot(true);
	settle.setInterval(kSettleMs);
	connect(&settle, &QTimer::timeout, this, &AsioStreamWatch::streamRecorded);
	connect(&notifier, &QWinEventNotifier::activated, this, [this]() {
		// Armed again before anyone reads, so a write during the read is seen.
		arm();
		settle.start();
	});

	try
	{
		// Only an existing key can be watched, and the host creates this one
		// with the first stream.
		systemRegistry().createKey(eapo::asio::StreamFacts::rootKey());
		key = WindowsRegistry::openKey(eapo::asio::StreamFacts::rootKey(), KEY_NOTIFY | KEY_WOW64_64KEY);
	}
	catch (const RegistryError& e)
	{
		LogF(L"ASIO streams are not watched: %s", e.getMessage().c_str());
		return;
	}
	notifier.setHandle(event.get());
	notifier.setEnabled(true);
	arm();
}

void AsioStreamWatch::arm()
{
	const LSTATUS status = RegNotifyChangeKeyValue(key.get(), TRUE,
		REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, event.get(), TRUE);
	if (status == ERROR_SUCCESS)
		return;
	LogF(L"ASIO streams are no longer watched: %s", win32::errorMessage(static_cast<DWORD>(status)).c_str());
	notifier.setEnabled(false);
}
