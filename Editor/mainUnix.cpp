/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <QApplication>
#include <QLibraryInfo>
#include <QSettings>
#include <QStyleFactory>
#include <QTranslator>
#include "MainWindow.h"
#include "CustomStyle.h"
#include "SkinManager.h"
#include "skins/SkinThemeData.h"
#include "helpers/EditorSettingsStore.h"
#include "helpers/GUIHelper.h"
#include "helpers/SpinBoxEditFieldFix.h"
#include "helpers/BackgroundProbe.h"
#include "dsp/FftwPlanningPolicy.h"
#ifdef EAPO_HOST_PREVIEW
#include "preview/PhoneShots.h"
#endif

int main(int argc, char* argv[])
{
	FftwPlanningPolicy::ensurePlannerThreadSafe();
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
	QCoreApplication::setAttribute(Qt::AA_Use96Dpi);
	int result = 0;
	bool restart;
	do
	{
		QApplication application(argc, argv);
		QCoreApplication::setOrganizationName(QStringLiteral("eqapoxt"));
		QCoreApplication::setApplicationName(QStringLiteral("Editor"));
#ifdef EAPO_HOST_PREVIEW
		if (application.arguments().contains(QStringLiteral("--phone-shots")))
			return PhoneShots::run(application.arguments());
#endif
		QSettings settings(EditorSettingsStore::path(EDITOR_REGPATH), QSettings::NativeFormat);
		const bool legacy = EditorSettings::adoptListMode(settings) == EditorSettings::ListMode::LegacyEditor;
		SpinBoxEditFieldFix::installIfAffected(application);
		if (legacy)
			SkinManager::instance()->applyHeritage();
		else
		{
			application.setStyle(new CustomStyle(QStyleFactory::create(QStringLiteral("Fusion"))));
			SkinThemeData::registerBundledFonts(true);
			const auto choice = EditorSettings::readSkinChoice(settings, GUIHelper::isSystemDarkMode());
			SkinManager::instance()->applySkin(choice.id, choice.dark);
		}
		const QString language = settings.value(QLatin1String(EditorSettings::Keys::Language)).toString();
		QLocale::setDefault(language.isEmpty() ? QLocale::system() : QLocale(language));
		QTranslator qtTranslator;
		QTranslator editorTranslator;
		if (qtTranslator.load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"), QStringLiteral(":/translations")))
			application.installTranslator(&qtTranslator);
		if (editorTranslator.load(QLocale(), QStringLiteral("Editor"), QStringLiteral("_"), QStringLiteral(":/translations")))
			application.installTranslator(&editorTranslator);
		const QDir configDir(EditorSettingsStore::configDirectory());
		MainWindow window(configDir, nullptr);
		window.show();
		if (window.isEmpty() && configDir.exists(QStringLiteral("config.txt")))
			window.load(configDir.filePath(QStringLiteral("config.txt")));
		result = application.exec();
		restart = window.shouldRestart();
	} while (restart);
	if (!BackgroundProbe::shutdown())
		std::_Exit(result);
	return result;
}
