/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

// The plug-ins this installation can load: what lies in the application's own
// plug-in folders. On Android a plug-in has to be copied into such a folder
// before the host may load it, so the VST card's 'Locate' step lists the
// folders and imports into them instead of pointing at a file elsewhere.
//
// Three kinds of plug-in can be listed. One built for Android runs in the
// isolated host as it is. One built for desktop Linux (glibc, aarch64) or for
// Windows (x86-64) needs the runtime the package carries
// (docs/adr/0002-android-port.md), which is unpacked into the application's
// files the first time such a plug-in is imported: about 410 MB, once. The
// library asks before it does that (unpackRuntime) and reports how far it is
// (progress). A build without that runtime refuses those plug-ins.
// GUI-thread interface.
class VstPluginLibrary : public QObject
{
	Q_OBJECT
public:
	enum class Kind { Android, Linux, Windows };
	struct Entry
	{
		QString name;      // shown to the user: the file or bundle name without its extension
		QString path;      // what a VSTPlugin line takes as Library
		bool vst3 = false;
		Kind kind = Kind::Android;
	};
	// What the library is doing for the import under way.
	enum class Activity
	{
		Idle,
		Copying,           // reading the picked document
		AwaitingConsent,   // the plug-in needs the runtime; unpackRuntime() or cancelImport() decides
		Unpacking,         // unpacking the runtime; done and total are bytes
	};
	struct Progress
	{
		Activity activity = Activity::Idle;
		qint64 done = 0;
		qint64 total = 0;  // 0 while unknown; in AwaitingConsent, what unpacking will write
	};
	using QObject::QObject;
	virtual QList<Entry> entries() const = 0;   // sorted by name, then format
	// Copies the picked document into the folder its kind belongs to. Returns
	// immediately; imported() or failed() follows, and changed() when the list
	// differs. An import that needs the runtime stops at AwaitingConsent.
	virtual void importFrom(const QUrl& source) = 0;
	virtual Progress progress() const = 0;
	bool busy() const { return progress().activity != Activity::Idle; }
	// Only in AwaitingConsent. unpackRuntime() continues the import;
	// cancelImport() drops it without imported() or failed().
	virtual void unpackRuntime() = 0;
	virtual void cancelImport() = 0;
	virtual void remove(const QString& path) = 0;
signals:
	void changed();
	void progressChanged();                     // activity or its counters
	void imported(const QString& path);
	void failed(const QString& message);        // one translated sentence
};

// The process-wide library, or nullptr where plug-ins cannot be hosted.
VstPluginLibrary* vstPluginLibrary();
