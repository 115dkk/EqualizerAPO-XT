/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	EQ APO XT Benchmark: measures how a configuration plays on a device.

	  BenchmarkApp [--config <file>] [--device <guid> [--capture]]
	  BenchmarkApp --mcp
	  BenchmarkApp --mcp-config | --mcp-command
	  BenchmarkApp --scene <name> [--skin <id>] [--light] [--lang <code>]
	  BenchmarkApp --shots <outDir> [--lang <code>]
	  BenchmarkApp --probe <outDir> [--config <file>] [--device <guid>] [--seconds <n>] [--stand-in-device]

	The Editor starts it with the open configuration and the selected device.
	Alone, it takes the installed configuration and the default playback
	device. The window follows the Editor's skin and language.

	--mcp serves benchmark tools over stdin and stdout without a window.
	--mcp-config prints the block that registers that server in a client's
	mcpServers settings, with this executable's own path filled in, and
	--mcp-command prints the Claude Code command that does the same; both
	exit at once.
	It ends with 0 when stdin closes, and with 4 when the client sends
	requests but has stopped reading the replies.

	--scene shows a canned scene instead of measuring, and --shots renders
	every canned scene for every skin in both finishes on whatever platform
	it is started on (QT_QPA_PLATFORM=offscreen for the review material).

	--probe measures for real without a person: it keeps pictures of the
	window while it measures and when it has ended, saves the record and
	the impulse response into outDir, and exits. Checks run it offscreen.
	--stand-in-device measures as a 48 kHz stereo device with 10 ms buffers,
	for a machine that has no audio device.
*/

#include <algorithm>
#include <cstdio>
#include <string>

#include <windows.h>
#include <string_view>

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
#include "BenchMcp.h"
#include "BenchTarget.h"
#include "BenchWindow.h"
#include "Editor/helpers/CrashHandler.h"
#include "Editor/helpers/PluginUiThreadBridge.h"
#include "filters/FilterFactoryRegistry.h"
#include "DeviceSelector/DeviceCaption.h"
#include "services/app/QtAppBootstrap.h"
#include "services/logging/Logging.h"
#include "services/registry/RegistryPaths.h"
#include "services/settings/EditorSettings.h"
#include "Editor/skins/SkinThemeData.h"
#include "skins/BenchSkinPainter.h"

namespace
{
bool filtersAvailable()
{
	// A build that lost the filter factories would measure every
	// configuration as an empty one and call it fine.
	if (FilterFactoryRegistry::knownConfigCommands().empty())
	{
		fprintf(stderr, "BenchmarkApp: no filter is linked in, so nothing can be measured\n");
		return false;
	}
	return true;
}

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

// What registers "BenchmarkApp --mcp" with a client, with this executable's
// own path in it: nobody has to find the installation folder or type it.
int printRegistration(bool command)
{
	std::wstring path(32768, L'\0');
	const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
	if (length == 0 || length >= path.size())
		return 2;
	path.resize(length);

	std::wstring text;
	if (command)
		text = L"claude mcp add eqapo-benchmark -- \"" + path + L"\" --mcp\n";
	else
	{
		std::wstring escaped;
		for (wchar_t c : path)
		{
			if (c == L'\\' || c == L'"')
				escaped += L'\\';
			escaped += c;
		}
		text = L"{\n  \"mcpServers\": {\n    \"eqapo-benchmark\": {\n      \"command\": \"" + escaped
			+ L"\",\n      \"args\": [\"--mcp\"]\n    }\n  }\n}\n";
	}

	// A pipe or a file gets UTF-8. Started from a console, a windowed
	// program has no output of its own: it borrows the console it was
	// started in.
	HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
	DWORD written = 0;
	if (out != nullptr && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN)
	{
		const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
		std::string utf8(static_cast<size_t>(size), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), size, nullptr, nullptr);
		return WriteFile(out, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr) ? 0 : 2;
	}
	if (!AttachConsole(ATTACH_PARENT_PROCESS))
		return 2;
	out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	if (out == INVALID_HANDLE_VALUE)
		return 2;
	const std::wstring shown = L"\n" + text;
	const bool ok = WriteConsoleW(out, shown.data(), static_cast<DWORD>(shown.size()), &written, nullptr) != FALSE;
	CloseHandle(out);
	return ok ? 0 : 2;
}
}

int main(int argc, char* argv[])
{
	for (int i = 1; i < argc; i++)
	{
		const std::string_view argument(argv[i]);
		if (argument == "--mcp-config" || argument == "--mcp-command")
			return printRegistration(argument == "--mcp-command");
	}
	const bool serve = std::find(argv + 1, argv + argc, std::string_view("--mcp")) != argv + argc;
	BenchMcp mcp;
	if (serve && !mcp.reserveOutput())
	{
		fprintf(stderr, "BenchmarkApp: cannot reserve stdout for MCP\n");
		return 2;
	}
	CrashHandler::install(L"BenchmarkApp");
	// The engine's messages and Qt's warnings go to the app's own file.
	if (!Logging::useUserFile(L"BenchmarkApp.log", false, false, false))
		Logging::useDefaultApoLog();
	QtAppBootstrap::installMessageHandler();
	// Qt's plug-ins ship in a qt folder beside the executable.
	QtAppBootstrap::addExecutableRelativePluginPath();

	QApplication app(argc, argv);
	QtAppBootstrap::addExecutableRelativePluginPath();
	if (serve)
	{
		if (!filtersAvailable())
			return 3;
		PluginUiThreadBridge::install();
		const int status = mcp.run(app);
		PluginUiThreadBridge::uninstall();
		return status;
	}
	const QStringList args = app.arguments();

	const QString shots = argumentAfter(args, QStringLiteral("--shots"));
	const QString sceneName = argumentAfter(args, QStringLiteral("--scene"));

	// The language chosen in the Editor, or the system's; the review material
	// names its own, and is English without one.
	const QString language = argumentAfter(args, QStringLiteral("--lang"));
	if (!language.isEmpty())
		QLocale::setDefault(QLocale(language));
	else if (!shots.isEmpty() || !sceneName.isEmpty())
		QLocale::setDefault(QLocale(QLocale::English));
	else
		QtAppBootstrap::applyUserLocale();
	QTranslator qtTranslator;
	QTranslator benchTranslator;
	QtAppBootstrap::installTranslators(app, QStringLiteral("BenchmarkApp"), qtTranslator, benchTranslator);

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

	if (!filtersAvailable())
		return 3;

	// Plug-ins open and close on this thread, as in the Editor.
	PluginUiThreadBridge::install();
	int result = 0;
	{
		const QString probe = argumentAfter(args, QStringLiteral("--probe"));
		const QString config = argumentAfter(args, QStringLiteral("--config"));
		BenchWindow window;
		if (!probe.isEmpty() && args.contains(QStringLiteral("--stand-in-device")) && !config.isEmpty())
			window.setTarget(BenchTarget::standIn(config));
		else
		{
			const QString device = argumentAfter(args, QStringLiteral("--device"));
			const bool capture = args.contains(QStringLiteral("--capture"));
			window.setReconnect([config, device, capture]() { return BenchTarget::resolve(config, device, capture); });
			window.setTarget(BenchTarget::resolve(config, device, capture));
		}
		window.resize(900, 640);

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
				QApplication::processEvents();
				if (probeStep == 0)
				{
					probeStep = 1;
					window.grab().save(out.filePath(QStringLiteral("probe_measured.png")));
					const bool recorded = window.saveRecordTo(out.filePath(QStringLiteral("probe_record.json")));
					fprintf(stderr, "BenchmarkApp probe: record %s\n", recorded ? "saved" : "not saved");
					window.saveResponseTo(out.filePath(QStringLiteral("probe-response.wav")));
					// Nothing to save: the configuration did not load.
					if (!window.isBusy())
						QApplication::exit(2);
				}
				else
				{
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
