/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QObject>
#include <QString>

// The runtime that Linux (glibc) and Windows plug-ins need, as the package
// carries it: an archive in the package that is unpacked once into the
// application's files (docs/adr/0002-android-port.md says what is in it).
// The plug-in library asks this port whether the runtime is there and has it
// unpacked; the engine and the host find the unpacked runtime on their own.
// GUI-thread interface; the work itself happens elsewhere.
class VstForeignRuntime : public QObject
{
	Q_OBJECT
public:
	enum class State
	{
		Absent,     // packaged, not unpacked on this device yet
		Unpacking,
		Ready,
		Failed,     // the last unpack failed; unpack() tries again
	};
	enum class Failure { None, Storage, Damaged, Other };
	struct Status
	{
		State state = State::Absent;
		qint64 done = 0;        // bytes written while Unpacking
		qint64 total = 0;       // bytes the unpacked runtime takes; 0 until known
		Failure failure = Failure::None;
	};
	using QObject::QObject;
	virtual Status status() const = 0;
	// Starts unpacking unless it is Ready or already Unpacking. Returns
	// immediately; changed() follows every change of status().
	virtual void unpack() = 0;
	// Where Windows plug-ins are kept: a folder inside the unpacked runtime's
	// C: drive. Empty unless the state is Ready. The path is the same after
	// every update of the application.
	virtual QString windowsPluginFolder() const = 0;
signals:
	void changed();
};

// The process-wide runtime, or nullptr where the package carries none.
VstForeignRuntime* vstForeignRuntime();
