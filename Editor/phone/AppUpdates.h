/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>

// The app updating itself from the Android betas the repository publishes
// (docs/adr/0002-android-port.md, 'Beta distribution'): it looks for a newer
// version, downloads it when the user asks and hands it to Android's
// installer. GUI-thread interface; the work happens in the app's Kotlin side.
class AppUpdates : public QObject
{
	Q_OBJECT
public:
	enum class State
	{
		Idle,             // not checked since the app started
		Checking,
		UpToDate,
		Available,        // a newer version is offered
		Downloading,
		Ready,            // downloaded and verified
		NeedsPermission,  // Android has not let the app install updates yet
		Installing,
		Failed,           // reason says why; an offer may remain
		Unsupported,      // this copy can never update itself (reason says why)
	};
	struct Status
	{
		State state = State::Idle;
		// Failed: network, rateLimited, notFound, badManifest, storage,
		// damaged, installFailed, incompatible. Unsupported: signature,
		// localBuild.
		QString reason;
		QString installed;    // the installed version's name
		QString offer;        // the offered version's name, empty if none
		QString channel;      // the offer's channel: beta or stable
		qint64 size = 0;      // the offered APK's bytes
		qint64 done = 0;      // bytes downloaded while Downloading
		QDateTime lastCheck;  // invalid if never checked
		bool autoCheck = true;
	};
	using QObject::QObject;
	virtual Status status() const = 0;
	// Each returns at once; changed() follows every change of status().
	virtual void check() = 0;
	virtual void download() = 0;
	virtual void cancel() = 0;
	virtual void install() = 0;
	// Looks again at what can change while the app is away (Android's
	// permission to install), when the app comes back to the front.
	virtual void refresh() = 0;
	virtual void setAutoCheck(bool on) = 0;
signals:
	void changed();
};

// The process-wide updater, or nullptr where the app cannot update itself
// this way (the desktop Editor, the host build).
AppUpdates* appUpdates();

#ifdef EAPO_HOST_PREVIEW
// The phone gallery stages its own stand-in.
void setAppUpdatesForPreview(AppUpdates* updates);
#endif
