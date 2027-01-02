/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include <string>
#include "services/registry/RegistryPaths.h"
#include "services/settings/EditorSettings.h"

#include <QApplication>
#include <QCoreApplication>
#include <QSettings>
#include <QStyleHints>
#include <QTranslator>

#include "Editor/skins/SkinThemeData.h"
#include "QtAppBootstrap.h"

#ifdef Q_OS_WIN
#include "platform/windows/WindowsPath.h"
#include "services/logging/Logging.h"
#include "services/logging/TaggedLogger.h"

namespace
{
QtMessageHandler previousMessageHandler = nullptr;

void forwardToProductLog(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
	const wchar_t* level = nullptr;
	switch (type)
	{
	case QtWarningMsg:
		level = L"WARN";
		break;
	case QtCriticalMsg:
		level = L"ERR";
		break;
	case QtFatalMsg:
		level = L"FATAL";
		break;
	default:
		break;
	}
	if (level != nullptr)
	{
		constexpr logging::TaggedLogger logLine(L"Qt");
		logLine(level, L"%s", reinterpret_cast<const wchar_t*>(message.utf16()));
	}

	// Qt answers the install with its own default handler when none was set,
	// so the console and debugger output stays what it was.
	if (previousMessageHandler != nullptr)
		previousMessageHandler(type, context, message);
}
}

namespace QtAppBootstrap
{

void installMessageHandler()
{
	QtMessageHandler previous = qInstallMessageHandler(forwardToProductLog);
	// A second call would otherwise make the handler forward to itself.
	if (previous != forwardToProductLog)
		previousMessageHandler = previous;
}

void startLogging(const wchar_t* fileName, Logging::Rotation rotation, bool enableTrace)
{
	if (!Logging::useUserFile(fileName, rotation, enableTrace, false, false))
		Logging::useDefaultApoLog();
	installMessageHandler();
}

void addExecutableRelativePluginPath(bool restricted)
{
	std::wstring pluginDir = pathutil::exeDirectory();
	QStringList paths;
	if (!pluginDir.empty())
	{
		pluginDir += L"\\qt";
		paths.append(QString::fromStdWString(pluginDir));
	}
	if (restricted)
		// Do not retain an elevated caller's QT_PLUGIN_PATH, even if resolving
		// our own directory failed (audit #467 TD-16).
		QCoreApplication::setLibraryPaths(paths);
	else if (!paths.empty())
		QCoreApplication::addLibraryPath(paths.front());
}

void applyEditorTheme(QApplication& app, void (*setHeritageTheme)(),
	void (*setActiveTheme)(const QString&, bool), void (*enableCaption)(bool))
{
	QSettings settings = EditorSettings::openStore();
	if (EditorSettings::readListMode(settings) == EditorSettings::ListMode::LegacyEditor)
	{
		// Neutral base forms in classic light colours for the painted chrome;
		// the stock sub-widgets keep the native style.
		setHeritageTheme();
		if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark)
			app.setStyle(QStringLiteral("fusion"));
		return;
	}

	const bool systemDark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
	const EditorSettings::SkinChoice choice = EditorSettings::readSkinChoice(settings, systemDark);
	SkinThemeData::applyToApplication(app, choice.id, choice.dark);
	setActiveTheme(choice.id, choice.dark);
	enableCaption(!settings.value(QLatin1String(EditorSettings::Keys::NativeTitleBar), false).toBool());
}

}
#endif

namespace QtAppBootstrap
{
void applyUserLocale()
{
	QSettings settings = EditorSettings::openStore();
	QVariant languageValue = settings.value(QLatin1String(EditorSettings::Keys::Language));
	if (languageValue.isValid()
#ifndef Q_OS_WIN
		&& !languageValue.toString().isEmpty()
#endif
	)
		QLocale::setDefault(QLocale(languageValue.toString()));
	else
		QLocale::setDefault(QLocale::system());
}

void installTranslators(QCoreApplication& app, const QString& catalogName, QTranslator& qtTranslator, QTranslator& appTranslator)
{
	if (qtTranslator.load(QLocale(), QStringLiteral(":/translations/qtbase"), QStringLiteral("_")))
		app.installTranslator(&qtTranslator);

	if (appTranslator.load(QLocale(), QStringLiteral(":/translations/") + catalogName, QStringLiteral("_")))
		app.installTranslator(&appTranslator);
}

}
