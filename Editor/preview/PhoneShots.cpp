/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneShots.h"

#include <cstdio>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLayout>
#include <QLocale>
#include <QPixmap>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QThread>
#include <QTranslator>

#include "Editor/CustomStyle.h"
#include "Editor/FilterTable.h"
#include "Editor/MainWindow.h"
#include "Editor/SkinManager.h"
#include "Editor/helpers/EditorSettingsStore.h"
#include "Editor/helpers/SpinBoxEditFieldFix.h"
#include "Editor/skins/SkinThemeData.h"
#include "services/registry/RegistryPaths.h"
#include "services/settings/EditorSettings.h"

namespace PhoneShots
{
namespace
{
struct Options
{
	QString outputDirectory;
	QSize size{412, 915};
	QStringList skins;
	QString config;
	QString language = QStringLiteral("en");
};

void usage()
{
	std::fprintf(stderr,
		"usage: Editor --phone-shots <outDir> [--shot-size <W>x<H>] "
		"[--shot-skins id,id,...] [--shot-config <file>] [--shot-language <code>]\n");
}

bool parseOptions(const QStringList& arguments, Options& options)
{
	const int command = arguments.indexOf(QStringLiteral("--phone-shots"));
	if (command < 0 || command + 1 >= arguments.size())
		return false;
	options.outputDirectory = arguments[command + 1];
	if (options.outputDirectory.startsWith(QLatin1Char('-')))
		return false;

	bool skinsGiven = false;
	for (int index = command + 2; index < arguments.size(); index += 2)
	{
		if (index + 1 >= arguments.size())
			return false;
		const QString option = arguments[index];
		const QString value = arguments[index + 1];
		if (option == QLatin1String("--shot-size"))
		{
			const QRegularExpressionMatch match = QRegularExpression(
				QStringLiteral("^([1-9][0-9]*)x([1-9][0-9]*)$")).match(value);
			if (!match.hasMatch())
				return false;
			options.size = QSize(match.captured(1).toInt(), match.captured(2).toInt());
			if (!options.size.isValid())
				return false;
		}
		else if (option == QLatin1String("--shot-skins"))
		{
			options.skins.clear();
			for (const QString& requested : value.split(QLatin1Char(','), Qt::SkipEmptyParts))
			{
				const QString id = requested.trimmed();
				if (!id.isEmpty() && !options.skins.contains(id))
					options.skins.append(id);
			}
			if (options.skins.isEmpty())
				return false;
			skinsGiven = true;
		}
		else if (option == QLatin1String("--shot-config"))
			options.config = value;
		else if (option == QLatin1String("--shot-language"))
		{
			if (value.isEmpty())
				return false;
			options.language = value;
		}
		else
			return false;
	}

	const QStringList available = SkinThemeData::ids();
	if (!skinsGiven)
	{
		options.skins = available;
		options.skins.append(QStringLiteral("heritage"));
	}
	for (const QString& id : options.skins)
	{
		if (id != QLatin1String("heritage") && !available.contains(id))
		{
			std::fprintf(stderr, "unknown shot skin: %s\n", qPrintable(id));
			return false;
		}
	}
	return true;
}

QStringList representativeLines()
{
	return {
		QString(),
		QStringLiteral("plain note line without a command"),
		QStringLiteral("# Living room preset - tuned by ear"),
		QStringLiteral("Preamp: -6 dB"),
		QStringLiteral("# Preamp: -3 dB"),
		QStringLiteral("Filter 1: ON PK Fc 1000 Hz Gain 6 dB Q 0.71"),
		QStringLiteral("Filter: ON IIR Order 2 Coefficients 0.2929 0.5858 0.2929 1.0 -0.0 0.1716"),
		QStringLiteral("Filter 4: ON AP Fc 900 Hz BW Oct 1"),
		QStringLiteral("Delay: 0 ms"),
		QStringLiteral("Hilbert: Shift=SL,SR Align=L,R Direction=-90"),
		QStringLiteral("Velvet: Mode=Dynamic Amount=85% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136"),
		QStringLiteral("GraphicEQ: 25 -4.5; 100 -2; 1000 0; 8000 3.5; 16000 1"),
		QStringLiteral("Copy: VC=0.5*L+0.5*R R=L"),
		QStringLiteral("Channel: L R"),
		QStringLiteral("NewChannel: VC VRL VRR"),
		QStringLiteral("Send: {0d6a0000-0000-4000-8000-000000000002} L=L+0.5*R R=R Latency=20"),
		QStringLiteral("Include: missing.txt"),
		QStringLiteral("Convolution: missing.wav"),
		QStringLiteral("MultiConvolution: L=0+1 R=2+3 missing.wav"),
		QStringLiteral("VSTPlugin: Library missing.vst3 Input Stereo Output Stereo"),
		QStringLiteral("Device: all"),
		QStringLiteral("Stage: pre-mix post-mix"),
		QStringLiteral("LoudnessCorrection: State 1 ReferenceLevel 0 ReferenceOffset 0 Attenuation 1.0"),
		QStringLiteral("SubwooferRouting: Profile \"missing.swxt.json\""),
		QStringLiteral("If: inputChannelCount == 2"),
		QStringLiteral("ElseIf: inputChannelCount == 6"),
		QStringLiteral("Else:"),
		QStringLiteral("EndIf:"),
		QStringLiteral("Eval: bass = 3")
	};
}

bool writeDefaultConfiguration(const QString& path)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	QByteArray bytes = representativeLines().join(QLatin1Char('\n')).toUtf8();
	bytes.append('\n');
	return file.write(bytes) == bytes.size();
}

void settleEvents()
{
	QElapsedTimer elapsed;
	elapsed.start();
	QEventLoop eventLoop;
	while (elapsed.elapsed() < 10000)
	{
		const bool processed = eventLoop.processEvents(QEventLoop::AllEvents);
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		const bool processedAfterDeletes = eventLoop.processEvents(QEventLoop::AllEvents);
		if (elapsed.elapsed() >= 300 && !processed && !processedAfterDeletes)
			break;
		QThread::msleep(5);
	}
}

QScrollArea* owningScrollArea(FilterTable* table)
{
	for (QWidget* parent = table == nullptr ? nullptr : table->parentWidget();
		parent != nullptr; parent = parent->parentWidget())
	{
		if (auto* area = qobject_cast<QScrollArea*>(parent))
			return area;
	}
	return nullptr;
}

bool savePicture(const QPixmap& picture, const QString& path, const MainWindow& window,
	const FilterTable& table)
{
	if (picture.isNull() || !picture.save(path, "PNG"))
		return false;
	const QImage image = picture.toImage();
	std::printf("PHONE_SHOT %s %dx%d minimumWindowWidth=%d contentWidth=%d\n",
		qPrintable(path), image.width(), image.height(), window.minimumSizeHint().width(), table.width());
	std::fflush(stdout);
	return true;
}

void setShotPreferences(const QString& skin, bool dark, bool heritage)
{
	QSettings settings(EditorSettingsStore::path(EDITOR_REGPATH), QSettings::NativeFormat);
	settings.clear();
	EditorSettings::writeSkinChoice(settings, { skin, dark });
	EditorSettings::writeListMode(settings, heritage
		? EditorSettings::ListMode::LegacyEditor : EditorSettings::ListMode::Cards);
	settings.setValue(QLatin1String(EditorSettings::Keys::InstantMode), false);
	settings.sync();
	QSettings perFile(EditorSettingsStore::path(EDITOR_PER_FILE_REGPATH), QSettings::NativeFormat);
	perFile.clear();
	perFile.sync();
}

bool renderShot(const Options& options, const QString& configPath, const QString& skin,
	bool dark, const QDir& output)
{
	const bool heritage = skin == QLatin1String("heritage");
	setShotPreferences(heritage ? QStringLiteral("studio") : skin, dark, heritage);
	if (heritage)
		SkinManager::instance()->applyHeritage();
	else
		SkinManager::instance()->applySkin(skin, dark);

	MainWindow window(QDir(EditorSettingsStore::configDirectory()), nullptr);
	window.probe().suppressPreferenceWrites();
	window.resize(options.size);
	window.load(configPath);
	window.show();
	settleEvents();

	FilterTable* table = window.probe().currentFilterTable();
	QScrollArea* area = owningScrollArea(table);
	if (table == nullptr || area == nullptr || table->layout() == nullptr)
	{
		std::fprintf(stderr, "phone shots: filter list was not created for %s\n", qPrintable(skin));
		return false;
	}

	const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
	const QString base = skin + QLatin1Char('_') + mode;
	bool ok = savePicture(window.grab(), output.filePath(base + QStringLiteral("_window.png")), window, *table);

	area->setWidgetResizable(false);
	const QSize contentHint = table->layout()->sizeHint();
	const int contentWidth = qMax(table->width(), area->viewport()->width());
	const int contentHeight = qMax(table->height(), contentHint.height());
	table->resize(qMax(1, contentWidth), qMax(1, contentHeight));
	table->layout()->activate();
	settleEvents();
	ok = savePicture(table->grab(), output.filePath(base + QStringLiteral("_cards.png")), window, *table) && ok;
	area->setWidgetResizable(true);
	window.hide();
	settleEvents();
	return ok;
}
}

int run(const QStringList& arguments)
{
	Options options;
	if (!parseOptions(arguments, options))
	{
		usage();
		return 2;
	}

	QTemporaryDir temporary;
	if (!temporary.isValid())
	{
		std::fprintf(stderr, "phone shots: cannot create temporary settings directory\n");
		return 1;
	}
	EditorSettingsStore::setTemporaryRoot(temporary.path());
	qputenv("XDG_CONFIG_HOME", QFile::encodeName(QDir(temporary.path()).filePath(QStringLiteral("xdg-config"))));
	qputenv("XDG_DATA_HOME", QFile::encodeName(QDir(temporary.path()).filePath(QStringLiteral("xdg-data"))));

	QDir output(QDir::cleanPath(options.outputDirectory));
	if (!output.mkpath(QStringLiteral(".")))
	{
		std::fprintf(stderr, "phone shots: cannot create output directory: %s\n", qPrintable(output.path()));
		return 1;
	}

	QString configPath = options.config;
	if (configPath.isEmpty())
	{
		configPath = QDir(EditorSettingsStore::configDirectory()).filePath(QStringLiteral("phone-shots.txt"));
		if (!writeDefaultConfiguration(configPath))
		{
			std::fprintf(stderr, "phone shots: cannot write default configuration\n");
			return 1;
		}
	}
	else
	{
		configPath = QFileInfo(configPath).absoluteFilePath();
		QFile config(configPath);
		if (!QFileInfo(config).isFile() || !config.open(QIODevice::ReadOnly))
		{
			std::fprintf(stderr, "phone shots: cannot read configuration: %s\n", qPrintable(configPath));
			return 1;
		}
	}

	QLocale::setDefault(QLocale(options.language));
	QTranslator qtTranslator;
	QTranslator editorTranslator;
	if (qtTranslator.load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"), QStringLiteral(":/translations")))
		qApp->installTranslator(&qtTranslator);
	if (editorTranslator.load(QLocale(), QStringLiteral("Editor"), QStringLiteral("_"), QStringLiteral(":/translations")))
		qApp->installTranslator(&editorTranslator);
	qApp->setStyle(new CustomStyle(QStyleFactory::create(QStringLiteral("Fusion"))));
	SkinThemeData::registerBundledFonts(true);
	SpinBoxEditFieldFix::installIfAffected(*qApp);

	bool succeeded = true;
	for (const QString& skin : options.skins)
	{
		if (skin == QLatin1String("heritage"))
			succeeded = renderShot(options, configPath, skin, false, output) && succeeded;
		else
		{
			for (const bool dark : { true, false })
				succeeded = renderShot(options, configPath, skin, dark, output) && succeeded;
		}
	}
	return succeeded ? 0 : 1;
}
}
