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
// plug-in folder. On Android a plug-in has to be copied into that folder
// before the host may load it, so the VST card's 'Locate' step lists the
// folder and imports into it instead of pointing at a file elsewhere.
// GUI-thread interface.
class VstPluginLibrary : public QObject
{
	Q_OBJECT
public:
	struct Entry
	{
		QString name;      // shown to the user: the file or bundle name without its extension
		QString path;      // what a VSTPlugin line takes as Library
		bool vst3 = false;
	};
	using QObject::QObject;
	virtual QList<Entry> entries() const = 0;   // sorted by name
	// Copies the picked document into the folder. Returns immediately;
	// imported() or failed() follows, and changed() when the list differs.
	virtual void importFrom(const QUrl& source) = 0;
	virtual bool busy() const = 0;              // an import is under way
	virtual void remove(const QString& path) = 0;
signals:
	void changed();
	void imported(const QString& path);
	void failed(const QString& message);        // one translated sentence
};

// The process-wide library, or nullptr where plug-ins cannot be hosted.
VstPluginLibrary* vstPluginLibrary();
