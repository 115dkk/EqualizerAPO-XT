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
#include "helpers/PointSizeDpi.h"
#include "helpers/SpinBoxEditFieldFix.h"
#include "helpers/BackgroundProbe.h"
#include "dsp/FftwPlanningPolicy.h"
#ifdef EAPO_HOST_PREVIEW
#include "preview/PhoneShots.h"
#include "preview/PhoneTouchCheck.h"
#endif
#ifdef Q_OS_ANDROID
#include <QDebug>
#include <QJniObject>
#include <QStandardPaths>

namespace
{
bool prepareAndroidProcessing()
{
	// Android AppDataLocation is Context.filesDir. Keep wisdom outside the
	// watched config directory, and set it before Qt's analysis FilterEngine.
	const QString config = EditorSettingsStore::configDirectory();
	const QString wisdom = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
		+ QStringLiteral("/fftw-wisdom");
	if (!qputenv("EAPO_XT_FFTW_WISDOM_DIR", wisdom.toUtf8()))
	{
		qCritical() << "Cannot set FFTW wisdom directory";
		return false;
	}
	const QJniObject configString = QJniObject::fromString(config);
	const QJniObject wisdomString = QJniObject::fromString(wisdom);
	const bool ready = QJniObject::callStaticMethod<jboolean>("dev/eqapoxt/app/Processing",
		"prepareEditorPaths", "(Ljava/lang/String;Ljava/lang/String;)Z",
		configString.object<jstring>(), wisdomString.object<jstring>()) == JNI_TRUE;
	if (!ready)
		qCritical() << "Editor/service configuration mismatch or session library initialization failure";
	return ready;
}
}
#endif

int main(int argc, char* argv[])
{
#ifdef Q_OS_ANDROID
	if (!prepareAndroidProcessing())
		return 1;
#endif
	FftwPlanningPolicy::ensurePlannerThreadSafe();
	// AA_Use96Dpi covers fonts with no paint device, pixmaps and images; on
	// Android, where the logical DPI is 72, PointSizeDpi gives the widgets'
	// point sizes the same 96 (helpers/PointSizeDpi.h).
	QCoreApplication::setAttribute(Qt::AA_Use96Dpi);
#ifdef Q_OS_ANDROID
	// Qt hands a QMenuBar to Android as the options menu. The Editor's menu
	// stays a widget: the desktop shell shows it in the window, and the phone
	// shell puts its own app bar in its place.
	QCoreApplication::setAttribute(Qt::AA_DontUseNativeMenuBar);
#endif
	int result = 0;
	bool restart;
	do
	{
		// Set before every QApplication: Qt puts the policy back to
		// PassThrough when one is destroyed (~QGuiApplicationPrivate), and the
		// Editor builds a new one when it restarts itself after a change of
		// language or of the list mode.
#ifdef Q_OS_ANDROID
		// A phone's density rarely gives a whole scale factor (600 dpi is
		// 3.75). Qt then cannot scroll by moving the pixels already drawn: it
		// does so only when the step is a whole number of device pixels
		// (QBackingStore::scroll), which at 3.75 is a step of 4, 8, 12 ...
		// logical pixels, and it repainted the whole list on most steps. A
		// slow drag on the card list took 45.8 ms a frame on such a phone.
		// The factor is therefore rounded: 3.75 becomes 4, and the shell,
		// laid out in logical pixels, comes out about 7% larger there.
		QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::Round);
#else
		QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif
		QApplication application(argc, argv);
#ifdef Q_OS_ANDROID
		PointSizeDpi::install(application);
#endif
		QCoreApplication::setOrganizationName(QStringLiteral("eqapoxt"));
		QCoreApplication::setApplicationName(QStringLiteral("Editor"));
#ifdef EAPO_HOST_PREVIEW
		if (application.arguments().contains(QStringLiteral("--phone-shots")))
			return PhoneShots::run(application.arguments());
		if (application.arguments().contains(QStringLiteral("--phone-touch-check")))
			return PhoneTouchCheck::run(application.arguments());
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
