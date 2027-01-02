/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>
#include <QTimer>
#include <QWinEventNotifier>

#include "platform/windows/Win32Event.h"
#include "platform/windows/Win32Resource.h"

// Tells the Editor that the engine host has recorded an ASIO stream
// (asio/StreamFacts.h): an application opened an entry, maybe at another
// sample rate than the one on screen (#696).
class AsioStreamWatch : public QObject
{
	Q_OBJECT

public:
	explicit AsioStreamWatch(QObject* parent = nullptr);

signals:
	// Once per recorded stream, after its last value has been written.
	void streamRecorded();

private:
	void arm();

	// The notifier waits on the event, and closing the key signals it, so the
	// notifier is declared last of the three and destroyed first.
	Win32Event event;
	winutil::UniqueRegistryKey key;
	QWinEventNotifier notifier;
	QTimer settle;
};
