/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include "services/settings/EditorSettings.h"

namespace EditorSettingsStore
{
using EditorSettings::temporaryRoot;
using EditorSettings::setTemporaryRoot;
using EditorSettings::path;

// Preserve main's disposable headless store on Windows while keeping the
// Android preferences in the application's private directory.
using EditorSettings::openStore;
using EditorSettings::openPerFileStore;

inline QString configDirectory()
{
	const QString directory = temporaryRoot().isEmpty()
		? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/config")
		: QDir(temporaryRoot()).filePath(QStringLiteral("config"));
	QDir().mkpath(directory);
	return directory;
}
}
