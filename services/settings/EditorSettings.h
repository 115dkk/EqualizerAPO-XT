/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QDir>
#include <QList>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <optional>

#include "services/registry/RegistryPaths.h"

// The per-file preference store (row preferences, scroll offsets): one group
// per configuration file, named by perFileGroup(). Here rather than in
// MainWindow.h so the FilterTable translation units and LegacyMigration do
// not need the main window's header for it (audit #348 TD-56).
#define EDITOR_PER_FILE_REGPATH EDITOR_REGPATH L"\\file-specific"

namespace EditorSettings
{
namespace Keys
{
// The UI language the Editor's language menu picks, read by the Editor,
// DeviceSelector (QtAppBootstrap::applyUserLocale) and the preferences
// reset. Absent means "follow the system".
inline constexpr char Language[] = "language";
inline constexpr char Skin[] = "interface/skin";
inline constexpr char Dark[] = "interface/dark";
// The filter list's presentation, as a word (see ListMode).
inline constexpr char ListMode[] = "interface/listMode";
// Up to v2.85 the same choice as a boolean. Read once when ListMode is
// absent; writeListMode removes it.
inline constexpr char RetiredLegacyRows[] = "interface/legacyRows";
inline constexpr char NativeTitleBar[] = "interface/nativeTitleBar";
// Off by default: file dialogs are the skinned widget-based ones. On, every
// file dialog is the Windows one (issue #508).
inline constexpr char NativeFileDialog[] = "interface/nativeFileDialog";
inline constexpr char KnobGainRange[] = "interface/knobGainRange";
// Analysis dock view choices. Stored under EDITOR_REGPATH like every other
// preference; they briefly lived in Qt's default QSettings location, which
// "Reset all global preferences" could not reach (audit #275 TD-01) - the
// migration in MainWindow.Analysis.cpp moves old values over once.
inline constexpr char AnalysisViewMetric[] = "analysis/viewMetric";
inline constexpr char AnalysisIncludeLatency[] = "analysis/includeLatency";
inline constexpr char GraphDockPosition[] = "interface/graphDockPosition";
// How much taller than its contents the analysis dock stands above or below
// the list: what the user dragged on top of the height the controls need.
// WindowState stores the dock's whole height, and a whole height keeps a blank
// band under the controls as soon as a skin or a version makes them shorter.
inline constexpr char AnalysisDockExtraHeight[] = "analysis/dockExtraHeight";
inline constexpr char Geometry[] = "geometry";
inline constexpr char WindowState[] = "windowState";
inline constexpr char InstantMode[] = "instantMode";
inline constexpr char AutomaticUpdates[] = "update/automatic";
inline constexpr char SelectedDevice[] = "selectedDevice";
inline constexpr char SelectedDeviceInput[] = "selectedDeviceInput";
inline constexpr char SelectedChannelMask[] = "selectedChannelMask";
inline constexpr char AnalysisStartFrom[] = "analysis/startFrom";
inline constexpr char AnalysisChannel[] = "analysis/channel";
inline constexpr char AnalysisResolution[] = "analysis/resolution";
inline constexpr char OpenFiles[] = "openFiles";
inline constexpr char TabIndex[] = "tabIndex";
inline constexpr char RecentFiles[] = "recentFiles";
inline constexpr char MigrationNoticeShown[] = "interface/migrationNoticeShown";
inline constexpr char RowPrefs[] = "rowPrefs";
inline constexpr char ScrollX[] = "scrollX";
inline constexpr char ScrollY[] = "scrollY";
inline constexpr char VstLastDir[] = "vst/lastDir";
}

// Every global Editor preference opens through this function. A headless check
// sets a disposable INI file for as long as it runs (EditorGates::runHeadless,
// then each check window for its own folder); every other run, a live-window
// check's included, opens the native EDITOR_REGPATH store (audit #566 TD-50).
inline QString testStoreFile;

inline void setTestStoreFile(const QString& fileName)
{
	testStoreFile = fileName;
}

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

inline QString configDirectory()
{
	const QString directory = temporaryRoot().isEmpty()
		? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/config")
		: QDir(temporaryRoot()).filePath(QStringLiteral("config"));
	QDir().mkpath(directory);
	return directory;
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

// An explicit empty file selects the saved preferences for read-only
// comparisons even while the headless store is active (audit #669 TD-50).
inline QSettings openStore(const QString& file = testStoreFile)
{
	if (!file.isEmpty())
		return QSettings(file, QSettings::IniFormat);
	return QSettings(path(EDITOR_REGPATH), QSettings::NativeFormat);
}

inline QSettings openPerFileStore()
{
	if (!testStoreFile.isEmpty())
		return QSettings(testStoreFile + QStringLiteral(".file-specific.ini"), QSettings::IniFormat);
	return QSettings(path(EDITOR_PER_FILE_REGPATH), QSettings::NativeFormat);
}

// A dock height the layout before AnalysisDockExtraHeight could reach without
// the user dragging it: its tallest control column, with the base-delay row
// that phase and group delay add and never took back.
inline constexpr int LegacyAnalysisDockCeiling = 360;

// The extra height the analysis dock gets when the window opens. A stored
// value is the user's. Without one - the first start after an update from a
// version that stored none - a restored height at or below the ceiling is
// taken for that layout's own doing and the dock fits its contents; a taller
// dock was dragged there and keeps its height.
inline int analysisDockExtraHeight(const QVariant& stored, int restoredHeight, int contentHeight)
{
	bool ok = false;
	const int value = stored.toInt(&ok);
	if (stored.isValid() && ok)
		return qMax(0, value);
	return restoredHeight > LegacyAnalysisDockCeiling ? qMax(0, restoredHeight - contentHeight) : 0;
}

// How the filter list is presented. Stored as a word, so a mode added later
// never renumbers a stored value.
enum class ListMode
{
	Cards,        // "cards"
	Rows,         // "rows"
	LegacyEditor  // "legacy"
};

// The stored word of a mode, and back. An unknown word gives nullopt.
inline QString listModeWord(ListMode mode)
{
	switch (mode)
	{
	case ListMode::Cards:
		return QStringLiteral("cards");
	case ListMode::Rows:
		return QStringLiteral("rows");
	case ListMode::LegacyEditor:
		return QStringLiteral("legacy");
	}
	return QString();
}

inline std::optional<ListMode> listModeFromWord(const QString& word)
{
	if (word == QLatin1String("cards"))
		return ListMode::Cards;
	if (word == QLatin1String("rows"))
		return ListMode::Rows;
	if (word == QLatin1String("legacy"))
		return ListMode::LegacyEditor;
	return std::nullopt;
}

// The saved presentation. The word under Keys::ListMode wins when it names a
// mode this build knows; a word it does not know (written by a newer build)
// reads as Cards. Without that key the retired boolean decides, and a
// registry with neither key reads as Cards.
inline ListMode readListMode(const QSettings& settings)
{
	if (settings.contains(QLatin1String(Keys::ListMode)))
		return listModeFromWord(settings.value(QLatin1String(Keys::ListMode)).toString()).value_or(ListMode::Cards);
	return settings.value(QLatin1String(Keys::RetiredLegacyRows), false).toBool()
		? ListMode::LegacyEditor : ListMode::Cards;
}

// Stores the word and removes the retired boolean.
inline void writeListMode(QSettings& settings, ListMode mode)
{
	settings.setValue(QLatin1String(Keys::ListMode), listModeWord(mode));
	settings.remove(QLatin1String(Keys::RetiredLegacyRows));
}

// The presentation the Editor starts in, decided once for a store that has
// none saved. A store with the word or the retired boolean reads as
// readListMode says and is left as it is. Without either, any other value of
// the interface group shows someone who ran a skinned build before the word
// existed (the Editor saves interface/skin every time it closes): they keep
// cards, which is what they had. A store with no interface value at all is a
// new installation and starts in Modern rows. The store existing proves
// nothing: it is the key the original Equalizer APO's editor keeps its window
// geometry in, so someone moving over from it is a new installation too.
// The answer is written down, so the question is asked once per machine.
// Only the Editor's interactive start calls this; DeviceSelector and the
// headless checks read with readListMode and never decide.
inline ListMode adoptListMode(QSettings& settings)
{
	if (settings.contains(QLatin1String(Keys::ListMode)) || settings.contains(QLatin1String(Keys::RetiredLegacyRows)))
		return readListMode(settings);

	settings.beginGroup(QStringLiteral("interface"));
	const bool ranSkinnedBuildBefore = !settings.childKeys().isEmpty();
	settings.endGroup();

	const ListMode mode = ranSkinnedBuildBefore ? ListMode::Cards : ListMode::Rows;
	writeListMode(settings, mode);
	return mode;
}

// The group a configuration file's per-file preferences live under: its
// native path with every backslash as '|', because a registry key name cannot
// hold a backslash. One spelling for the writer, the reader and the legacy
// migration that moves a file's preferences to its new path.
inline QString perFileGroup(const QString& configPath)
{
	return QDir::toNativeSeparators(configPath).replace(QLatin1Char('\\'), QLatin1Char('|'));
}

struct DeviceChoice
{
	QString guid;
	QString name;
	bool input = false;
};

inline void writeSelectedDevice(QSettings& settings, const DeviceChoice& choice)
{
	// Voicemeeter strips have no endpoint GUID. Keep their name identity;
	// ASIO playback and capture share a CLSID, so retain direction separately.
	settings.setValue(QLatin1String(Keys::SelectedDevice), choice.guid.isEmpty() ? choice.name : choice.guid);
	settings.setValue(QLatin1String(Keys::SelectedDeviceInput), choice.input);
}

inline int readSelectedDevice(QSettings& settings, const QList<DeviceChoice>& choices)
{
	const QString saved = settings.value(QLatin1String(Keys::SelectedDevice)).toString();
	if (saved.isEmpty())
		return -1;
	const QVariant input = settings.value(QLatin1String(Keys::SelectedDeviceInput));
	bool guidMatched = false;
	for (int i = 0; i < choices.size(); i++)
	{
		if (!choices[i].guid.isEmpty() && choices[i].guid.compare(saved, Qt::CaseInsensitive) == 0)
		{
			guidMatched = true;
			if (!input.isValid() || choices[i].input == input.toBool())
				return i;
		}
	}
	if (guidMatched)
		return -1;
	// A pre-GUID preference contains getDeviceString(), including its connection
	// name. Migrate only an actual match (audit #467 TD-50).
	for (int i = 0; i < choices.size(); i++)
	{
		if (!choices[i].name.isEmpty() && choices[i].name.compare(saved, Qt::CaseInsensitive) == 0)
		{
			writeSelectedDevice(settings, choices[i]);
			return i;
		}
	}
	return -1;
}

struct SkinChoice
{
	QString id;
	bool dark = false;
};

inline SkinChoice readSkinChoice(const QSettings& settings, bool defaultDark)
{
	return {
		settings.value(QLatin1String(Keys::Skin), QStringLiteral("studio")).toString(),
		settings.value(QLatin1String(Keys::Dark), defaultDark).toBool()
	};
}

inline void writeSkinChoice(QSettings& settings, const SkinChoice& choice)
{
	settings.setValue(QLatin1String(Keys::Skin), choice.id);
	settings.setValue(QLatin1String(Keys::Dark), choice.dark);
}

inline bool readAutomaticUpdates(const QSettings& settings)
{
	const QVariant saved = settings.value(QLatin1String(Keys::AutomaticUpdates));
	if (!saved.isValid())
		return true;

	const QString text = saved.toString().trimmed();
	if (text.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0 || text == QLatin1String("0"))
		return false;
	if (text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0 || text == QLatin1String("1"))
		return true;
	return true;
}

inline void writeAutomaticUpdates(QSettings& settings, bool enabled)
{
	settings.setValue(QLatin1String(Keys::AutomaticUpdates), enabled);
}
}
