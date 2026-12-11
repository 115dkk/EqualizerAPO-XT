/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	EQ APO XT Benchmark: measures how a configuration plays on a device.

	  BenchmarkApp [--config <file>] [--device <guid>]
	  BenchmarkApp --scene <name> [--skin <id>] [--light] [--lang <code>]
	  BenchmarkApp --shots <outDir> [--lang <code>]
	  BenchmarkApp --probe <outDir> [--config <file>] [--device <guid>] [--seconds <n>]

	The Editor starts it with the open configuration and the selected device.
	Alone, it takes the installed configuration and the default playback
	device. The window follows the Editor's skin and language.

	--scene shows a canned scene instead of measuring, and --shots renders
	every canned scene for every skin in both finishes on whatever platform
	it is started on (QT_QPA_PLATFORM=offscreen for the review material).

	--probe measures for real without a person: it keeps pictures of the
	window while it measures and when it has ended, saves the record and
	the impulse response into outDir, and exits. Checks run it offscreen.
*/

#include <cstdio>

#include <QApplication>
#include <QDir>
#include <QLocale>
#include <QSettings>
#include <QStyle>
#include <QStyleHints>
#include <QTimer>
#include <QLayout>
#include <QTranslator>

#include "BenchFixtures.h"
#include "BenchTarget.h"
#include "BenchWindow.h"
#include "Editor/helpers/PluginUiThreadBridge.h"
#include "filters/FilterFactoryRegistry.h"
#include "DeviceSelector/DeviceCaption.h"
#include "services/registry/RegistryPaths.h"
#include "services/settings/EditorSettings.h"
#include "Editor/skins/SkinThemeData.h"
#include "skins/BenchSkinPainter.h"

namespace
{
QString argumentAfter(const QStringList& args, const QString& flag)
{
	const int index = args.indexOf(flag);
	return index >= 0 && index + 1 < args.size() ? args[index + 1] : QString();
}

void dress(QApplication& app, const QString& skinId, bool dark)
{
	SkinThemeData::applyToApplication(app, skinId, dark);
	BenchSkinPainter::setActiveTheme(skinId, dark);
}

// The skin the user picked in the Editor, the Legacy editor's classic look
// when the Editor runs that, and the Editor's choice of caption: the same
// rules Device Selector follows.
void applyEditorTheme(QApplication& app)
{
	QSettings settings(QString::fromWCharArray(EDITOR_REGPATH), QSettings::NativeFormat);
	if (EditorSettings::readListMode(settings) == EditorSettings::ListMode::LegacyEditor)
	{
		BenchSkinPainter::setHeritageTheme();
		if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark)
			app.setStyle(QStringLiteral("fusion"));
		return;
	}
	const bool systemDark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
	const EditorSettings::SkinChoice choice = EditorSettings::readSkinChoice(settings, systemDark);
	dress(app, choice.id, choice.dark);
	DeviceCaption::enable(!settings.value(QLatin1String(EditorSettings::Keys::NativeTitleBar), false).toBool());
}

bool saveShot(BenchWindow& window, const QString& file)
{
	window.ensurePolished();
	const int width = 900;
	window.resize(width, 10);
	window.show();
	QApplication::processEvents();
	window.resize(width, qMax(window.sizeHint().height(), window.layout()->totalHeightForWidth(width)));
	QApplication::processEvents();
	// The offscreen pointer rests at the window's corner and the first
	// control holds the focus: neither belongs in a resting shot.
	if (QWidget* focused = QApplication::focusWidget())
		focused->clearFocus();
	QApplication::processEvents();
	if (!window.grab().save(file))
	{
		fprintf(stderr, "BenchmarkApp shots: failed to save %s\n", qPrintable(file));
		return false;
	}
	return true;
}

int runShots(QApplication& app, const QString& out)
{
	QDir outDir(out);
	if (!outDir.exists() && !QDir().mkpath(outDir.absolutePath()))
	{
		fprintf(stderr, "BenchmarkApp shots: cannot create %s\n", qPrintable(outDir.absolutePath()));
		return 2;
	}
	// The captions a skinned session sees.
	DeviceCaption::enable(true);
	int failures = 0;
	for (const QString& skinId : SkinThemeData::ids())
	{
		for (int darkIndex = 0; darkIndex < 2; darkIndex++)
		{
			const bool dark = darkIndex == 0;
			dress(app, skinId, dark);
			const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
			for (const QString& name : BenchFixtures::names())
			{
				BenchWindow window;
				window.setScene(BenchFixtures::scene(name));
				if (!saveShot(window, outDir.filePath(QStringLiteral("bench_%1_%2_%3.png").arg(skinId, mode, name))))
					failures++;
			}
			BenchWindow window;
			window.setScene(BenchFixtures::scene(QStringLiteral("passed")));
			window.openConditions();
			if (!saveShot(window, outDir.filePath(QStringLiteral("bench_%1_%2_conditions.png").arg(skinId, mode))))
				failures++;
		}
	}
	// The Legacy editor look: no sheet, the style's own palette, the native
	// caption, neutral forms.
	app.setStyleSheet(QString());
	app.setPalette(app.style()->standardPalette());
	DeviceCaption::enable(false);
	BenchSkinPainter::setHeritageTheme();
	for (const QString& name : BenchFixtures::names())
	{
		BenchWindow window;
		window.setScene(BenchFixtures::scene(name));
		if (!saveShot(window, outDir.filePath(QStringLiteral("bench_heritage_light_%1.png").arg(name))))
			failures++;
	}
	fprintf(stderr, "BenchmarkApp shots: %d failures\n", failures);
	return failures == 0 ? 0 : 1;
}
}

int main(int argc, char* argv[])
{
	QApplication app(argc, argv);
	const QStringList args = app.arguments();

	const QString shots = argumentAfter(args, QStringLiteral("--shots"));
	const QString sceneName = argumentAfter(args, QStringLiteral("--scene"));
	const bool canned = !shots.isEmpty() || !sceneName.isEmpty();

	// The Editor's language; the review material names its own.
	QString language = argumentAfter(args, QStringLiteral("--lang"));
	if (language.isEmpty() && !canned)
	{
		QSettings settings(QString::fromWCharArray(EDITOR_REGPATH), QSettings::NativeFormat);
		language = settings.value(QStringLiteral("language")).toString();
		if (language.isEmpty())
			language = QLocale::system().name();
	}
	if (canned)
		QLocale::setDefault(QLocale(language.isEmpty() ? QStringLiteral("en") : language));
	QTranslator translator;
	if (!language.isEmpty() && !language.startsWith(QStringLiteral("en")))
	{
		if (translator.load(QStringLiteral(":/translations/BenchmarkApp_%1.qm").arg(language))
			|| translator.load(QStringLiteral(":/translations/BenchmarkApp_%1.qm").arg(language.section(QLatin1Char('_'), 0, 0))))
			app.installTranslator(&translator);
		else if (canned)
			fprintf(stderr, "BenchmarkApp: no translation for \"%s\"\n", qPrintable(language));
	}

	if (!shots.isEmpty())
		return runShots(app, shots);

	const QString skinId = argumentAfter(args, QStringLiteral("--skin"));
	if (skinId.isEmpty())
		applyEditorTheme(app);
	else
	{
		dress(app, skinId, !args.contains(QStringLiteral("--light")));
		DeviceCaption::enable(true);
	}

	if (!sceneName.isEmpty())
	{
		BenchWindow window;
		window.setScene(BenchFixtures::scene(sceneName));
		window.resize(900, 640);
		window.show();
		return app.exec();
	}

	// A build that lost the filter factories would measure every
	// configuration as an empty one and call it fine.
	if (FilterFactoryRegistry::knownConfigCommands().empty())
	{
		fprintf(stderr, "BenchmarkApp: no filter is linked in, so nothing can be measured\n");
		return 3;
	}

	// Plug-ins open and close on this thread, as in the Editor.
	PluginUiThreadBridge::install();
	int result = 0;
	{
		BenchWindow window;
		window.setTarget(BenchTarget::resolve(argumentAfter(args, QStringLiteral("--config")),
			argumentAfter(args, QStringLiteral("--device"))));
		window.resize(900, 640);

		const QString probe = argumentAfter(args, QStringLiteral("--probe"));
		int probeStep = 0;
		if (!probe.isEmpty())
		{
			QDir().mkpath(probe);
			const QDir out(probe);
			const QString seconds = argumentAfter(args, QStringLiteral("--seconds"));
			if (!seconds.isEmpty())
				window.setLength(seconds.toInt());
			QTimer::singleShot(2500, &window, [&window, out]() {
				window.grab().save(out.filePath(QStringLiteral("probe_measuring.png")));
				// Nothing started: there is no device to measure on.
				if (!window.isBusy())
					QApplication::exit(2);
			});
			QObject::connect(&window, &BenchWindow::settled, &window, [&window, &probeStep, out]() {
				if (probeStep == 0)
				{
					probeStep = 1;
					QApplication::processEvents();
					window.grab().save(out.filePath(QStringLiteral("probe_measured.png")));
					const bool recorded = window.saveRecordTo(out.filePath(QStringLiteral("probe_record.json")));
					fprintf(stderr, "BenchmarkApp probe: record %s\n", recorded ? "saved" : "not saved");
					window.saveResponseTo(out.filePath(QStringLiteral("probe-response.wav")));
					QTimer::singleShot(0, &window, [&window, &probeStep]() {
						// Nothing to save: no device, or the configuration did not load.
						if (probeStep == 1 && !window.isBusy())
							QApplication::exit(2);
					});
				}
				else
				{
					QApplication::processEvents();
					window.grab().save(out.filePath(QStringLiteral("probe_saved.png")));
					QApplication::exit(0);
				}
			}, Qt::QueuedConnection);
		}
		window.show();
		result = app.exec();
	}
	PluginUiThreadBridge::uninstall();
	return result;
}
