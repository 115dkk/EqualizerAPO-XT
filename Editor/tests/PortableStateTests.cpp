/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>
#include "Editor/helpers/EditorSettingsStore.h"
#include "Editor/widgets/cards/VstCardBackend.h"
#include "Editor/MainWindowParts/OpenDocument.h"

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QCoreApplication::setOrganizationName(QStringLiteral("eqapoxt-test"));
	QCoreApplication::setApplicationName(QStringLiteral("portable-state"));
	QTemporaryDir directory(QDir::current().filePath(QStringLiteral("state-test-XXXXXX")));
	if (!directory.isValid())
		return 1;
	qputenv("XDG_CONFIG_HOME", directory.path().toUtf8());
	int failures = 0;
	const auto check = [&failures](bool ok, const char* message) {
		if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); ++failures; }
	};
	VstCardBackend::Parameters parameters{{L"gain", 0.25f}};
	const std::wstring chunk = L"AAECAwQ=";
	auto backend = makeVstCardBackend(VstCardBackend::Row::Card, L"plugin.so", chunk, parameters);
	check(!backend->loaded() && !backend->panelsAvailable(), "unavailable host has no panel");
	check(backend->chunkData() == chunk && backend->paramMap() == parameters, "opaque state survives unavailable load");
	int stateChanges = 0;
	QObject::connect(backend.get(), &VstCardBackend::stateChanged, backend.get(), [&stateChanges] { ++stateChanges; });
	backend->requestPlugin();
	backend->requestEmbed(true);
	check(!backend->embedded() && !backend->embedPending() && !backend->requestPanel(nullptr), "no native panel can be opened");
	backend->replaceLibrary(QStringLiteral("/new/plugin.so"));
	check(stateChanges == 1 && backend->libraryPath() == QStringLiteral("/new/plugin.so"), "path edit notifies the row");
	check(backend->chunkData() == chunk && backend->paramMap() == parameters, "repairing a path preserves saved state");
	check(!backend->libraryDiffers(QStringLiteral("/new/plugin.so")), "unchanged path does not replace state");
	backend->setAutoApplyDialog(false);
	check(!backend->autoApplyDialog(), "panel preference is retained without a host");
	for (const QString& path : {QStringLiteral("plugin.so"), QStringLiteral("C:\\VST\\plugin.dll"), QString()})
		check(QDir(backend->defaultPluginsDirectory()).relativeFilePath(path) == path, "relative library text round-trips");
	const QString global = EditorSettingsStore::path(EDITOR_REGPATH);
	const QString perFile = EditorSettingsStore::path(EDITOR_PER_FILE_REGPATH);
	check(QDir::isAbsolutePath(global) && global != perFile, "settings stores have distinct absolute paths");
	{
		QSettings settings = EditorSettings::openStore();
		settings.setValue(QStringLiteral("interface/skin"), QStringLiteral("matrix"));
		settings.sync();
		check(settings.status() == QSettings::NoError, "settings write succeeds");
	}
	{
		QSettings settings = EditorSettings::openStore();
		check(settings.value(QStringLiteral("interface/skin")) == QStringLiteral("matrix"), "settings persist across instances");
		QSettings files = EditorSettings::openPerFileStore();
		check(!files.contains(QStringLiteral("interface/skin")), "per-file preferences are isolated");
	}
	const QString testStore = directory.filePath(QStringLiteral("headless.ini"));
	EditorSettings::setTestStoreFile(testStore);
	{
		QSettings settings = EditorSettingsStore::openStore();
		check(settings.fileName() == testStore, "headless store override is honored");
		settings.setValue(QStringLiteral("interface/skin"), QStringLiteral("rack"));
		settings.sync();
		check(settings.status() == QSettings::NoError, "headless settings write succeeds");
	}
	EditorSettings::setTestStoreFile(QString());
	{
		QSettings settings = EditorSettingsStore::openStore();
		check(settings.fileName() == global, "clearing the override restores the private store");
		check(settings.value(QStringLiteral("interface/skin")) == QStringLiteral("matrix"),
			"headless writes leave normal preferences untouched");
	}
	check(DocumentPaths::sameFile(QStringLiteral("/config/sub/../config.txt"), QStringLiteral("/config/config.txt")),
		"document paths normalize redundant components");
	check(!DocumentPaths::sameFile(QStringLiteral("/config/Config.txt"), QStringLiteral("/config/config.txt")),
		"non-Windows document identity distinguishes case");
	check(DocumentPaths::findOpenDocument({QStringLiteral("/config/Config.txt"), QStringLiteral("/config/config.txt")},
		QStringLiteral("/config/config.txt")) == 1, "case-distinct documents keep separate tabs");
	const QString home = QStringLiteral("/config/config.txt");
	check(DocumentPaths::stackOverHome({QStringLiteral("/config/bass.txt"), home, QStringLiteral("/config/room.txt"),
			QStringLiteral("/config/sub/../bass.txt")}, home, true)
		== QStringList({home, QStringLiteral("/config/bass.txt"), QStringLiteral("/config/room.txt")}),
		"the phone's stack restores with home at the bottom and each file once");
	check(DocumentPaths::stackOverHome({home, QStringLiteral("/config/bass.txt")}, home, false)
		== QStringList({QStringLiteral("/config/bass.txt")}), "a home file that is gone is not restored");
	std::printf("Portable state tests: %d failure(s)\n", failures);
	return failures == 0 ? 0 : 1;
}
