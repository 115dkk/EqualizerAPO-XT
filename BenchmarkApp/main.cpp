/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	EQ APO XT Benchmark, as a mock-up: the window with canned scenes, no
	engine behind it.

	  BenchmarkApp [--skin <id>] [--light] [--scene <name>] [--lang <code>]
	  BenchmarkApp --shots <outDir> [--lang <code>]

	--shots renders every scene for every skin in both finishes on whatever
	platform it is started on (QT_QPA_PLATFORM=offscreen for the review
	material).
*/

#include <cstdio>

#include <QApplication>
#include <QDir>
#include <QSettings>
#include <QStyle>
#include <QStyleHints>
#include <QLayout>
#include <QTranslator>

#include "BenchFixtures.h"
#include "BenchWindow.h"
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

	QTranslator translator;
	const QString language = argumentAfter(args, QStringLiteral("--lang"));
	if (!language.isEmpty() && language != QStringLiteral("en"))
	{
		if (translator.load(QStringLiteral(":/translations/BenchmarkApp_%1.qm").arg(language)))
			app.installTranslator(&translator);
		else
			fprintf(stderr, "BenchmarkApp: no translation for \"%s\"\n", qPrintable(language));
	}

	const QString shots = argumentAfter(args, QStringLiteral("--shots"));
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

	QString sceneName = argumentAfter(args, QStringLiteral("--scene"));
	if (sceneName.isEmpty())
		sceneName = QStringLiteral("passed");
	BenchWindow window;
	window.setScene(BenchFixtures::scene(sceneName));
	window.resize(900, 640);
	window.show();
	return app.exec();
}
