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
inline QString& temporaryRoot()
{
	static QString root;
	return root;
}

inline void setTemporaryRoot(const QString& root)
{
	temporaryRoot() = QDir::cleanPath(root);
	QDir().mkpath(temporaryRoot());
}

inline QString path(const wchar_t* registryPath)
{
#ifdef Q_OS_WIN
	return QString::fromWCharArray(registryPath);
#else
	const QString directory = temporaryRoot().isEmpty()
		? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
		: QDir(temporaryRoot()).filePath(QStringLiteral("settings"));
	QDir().mkpath(directory);
	const bool perFile = QString::fromWCharArray(registryPath) == QString::fromWCharArray(EDITOR_PER_FILE_REGPATH);
	return QDir(directory).filePath(perFile ? QStringLiteral("file-specific.ini") : QStringLiteral("editor.ini"));
#endif
}

// Preserve main's disposable headless store on Windows while keeping the
// Android preferences in the application's private directory.
inline QSettings openStore()
{
#ifdef Q_OS_WIN
	return EditorSettings::openStore();
#else
	if (!EditorSettings::testStoreFile.isEmpty())
		return EditorSettings::openStore();
	return QSettings(path(EDITOR_REGPATH), QSettings::NativeFormat);
#endif
}

inline QString configDirectory()
{
	const QString directory = temporaryRoot().isEmpty()
		? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/config")
		: QDir(temporaryRoot()).filePath(QStringLiteral("config"));
	QDir().mkpath(directory);
	return directory;
}
}
