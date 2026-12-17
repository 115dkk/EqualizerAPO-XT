/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2024  Jonas Thedering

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

#include "stdafx.h"
#include "services/registry/RegistryPaths.h"
#include <devices/DeviceAPOInfo.h>
#include <devices/DevicePlan.h>
#include <devices/DeviceChange.h>
#include <devices/DeviceUninstallSweep.h>
#include <services/registry/WindowsRegistry.h>
#include <ObjBase.h>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QMessageBox>
#include <QRegularExpression>
#include <cstdarg>
#include <io.h>
#include <cstring>
#include <QFontDatabase>
#include <QSettings>
#include <QStyleFactory>
#include <QtWidgets/QApplication>
#include <devices/VoicemeeterAPOInfo.h>
#include <winsock2.h>
#include "ReceiveThread.h"
#include <devices/ResidentHostLauncher.h>
#include "DeviceCaption.h"
#include "DeviceSelector.h"
#include "DeviceTestThread.h"
#include <services/registry/DeviceAPOInfoKeys.h>
#include <services/windows/WindowsService.h>
#include "ScreenshotHarness.h"
#include "skins/DeviceSkinPainter.h"
#include "services/app/QtAppBootstrap.h"
#include "services/settings/EditorSettings.h"
#include "Editor/skins/SkinThemeData.h"
#include "services/install/ApoRegistration.h"
#include "services/diagnostics/InstallDiagnostics.h"
#include "services/logging/Logging.h"
#include "Editor/helpers/CrashHandler.h"

namespace
{
// The skin the user picked in the Editor (registry interface/skin +
// interface/dark; both default to the Editor's own defaults, so a machine
// that never chose gets Studio). In the legacy editor the dialog keeps its
// classic native look, matching the Editor's choice. The windows take the
// skin's caption too, unless the Editor was told to keep the native one
// (interface/nativeTitleBar) or runs the heritage look.
void applyEditorTheme(QApplication& app)
{
	QSettings settings(QString::fromWCharArray(EDITOR_REGPATH), QSettings::NativeFormat);
	if (EditorSettings::readListMode(settings) == EditorSettings::ListMode::LegacyEditor)
	{
		// Neutral base forms in classic light colours for the painted chrome;
		// the stock sub-widgets keep the native style.
		DeviceSkinPainter::setHeritageTheme();
		if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark)
			app.setStyle(QStringLiteral("fusion"));
		return;
	}

	const bool systemDark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
	const EditorSettings::SkinChoice choice = EditorSettings::readSkinChoice(settings, systemDark);
	SkinThemeData::applyToApplication(app, choice.id, choice.dark);
	DeviceSkinPainter::setActiveTheme(choice.id, choice.dark);
	DeviceCaption::enable(!settings.value(QLatin1String(EditorSettings::Keys::NativeTitleBar), false).toBool());
}

// --diagnose checks the install path without changing the installation.
// The check is read-only, but DeviceSelector's manifest requires elevation
// for every run, including this one.
//
// The report goes to a file and, when this process was started from a console, to
// that console as well. DeviceSelector is a GUI-subsystem executable, so its
// stdout is not connected to the shell that launched it until we attach: without
// AttachConsole a user running "DeviceSelector --diagnose" from PowerShell would
// see nothing at all and reasonably conclude the switch does not work.
int runDiagnose(QApplication& app)
{
	Q_UNUSED(app);

	const std::wstring reportPath = InstallDiagnostics::writeReport();
	if (reportPath.empty())
	{
		// The console form already printed everything; a message box is only
		// needed when there is no console and nothing on disk either, which means
		// the report went nowhere.
		QMessageBox::warning(nullptr, QStringLiteral("Equalizer APO"),
			QStringLiteral("The diagnostics report could not be written."));
		return 1;
	}

	// Started by double-click or from the Start menu: the path is the only useful
	// thing to say, and a modal box is the only place to say it. Harmless when a
	// console was attached as well - the same content is in both.
	QMessageBox::information(nullptr, QStringLiteral("Equalizer APO"),
		QStringLiteral("Diagnostics written to\n%1")
			.arg(QDir::toNativeSeparators(QString::fromStdWString(reportPath))));
	return 0;
}

// Console output for the headless commands. DeviceSelector is a GUI-subsystem
// executable, so nothing it prints reaches the shell that launched it until
// the parent console is attached - the same step runDiagnose's report takes.
class ConsoleAttachment
{
public:
	ConsoleAttachment()
	{
		if (!AttachConsole(ATTACH_PARENT_PROCESS))
			return;
		attached = true;
		// A reopen that fails leaves that stream where it was; the log still
		// gets every line, so the failure is recorded and nothing more.
		FILE* stream = nullptr;
		if (freopen_s(&stream, "CONOUT$", "w", stdout) != 0 || freopen_s(&stream, "CONOUT$", "w", stderr) != 0)
			LogFStatic(L"Could not route the console output to the attached console; see this log instead");
	}

	~ConsoleAttachment()
	{
		fflush(stdout);
		fflush(stderr);
		if (attached)
			FreeConsole();
	}

private:
	bool attached = false;
};

QString plainText(const QString& html)
{
	QString text = html;
	text.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
	return text;
}

// Wide text to a CRT stream without passing it through a code page: a console
// takes it as UTF-16 through WriteConsoleW, anything else (a pipe, a
// redirected file) gets UTF-8. fputws converted through the CRT locale, which
// lost the Korean messages on consoles whose code page could not hold them
// (audit #348 TD-53). The stream's own handle is asked rather than
// GetStdHandle, because ConsoleAttachment rebinds the CRT stream with
// freopen_s and leaves the Win32 standard handle where it was.
void writeWide(FILE* stream, const wchar_t* text, size_t length)
{
	fflush(stream);
	const int descriptor = _fileno(stream);
	if (descriptor >= 0)
	{
		const HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(descriptor));
		DWORD mode = 0;
		if (handle != INVALID_HANDLE_VALUE && handle != nullptr && GetConsoleMode(handle, &mode))
		{
			DWORD written = 0;
			WriteConsoleW(handle, text, static_cast<DWORD>(length), &written, nullptr);
			return;
		}
	}
	const QByteArray utf8 = QString::fromWCharArray(text, static_cast<qsizetype>(length)).toUtf8();
	fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stream);
	fflush(stream);
}

// The headless commands' output goes to the attached console and to
// DeviceSelector.log both: a CI runner has no console to attach to, and the
// log is what its job uploads.
void say(const wchar_t* format, ...)
{
	wchar_t line[2048];
	va_list args;
	va_start(args, format);
	_vsnwprintf_s(line, _TRUNCATE, format, args);
	va_end(args);
	writeWide(stderr, line, wcslen(line));
	size_t length = wcslen(line);
	while (length > 0 && (line[length - 1] == L'\n' || line[length - 1] == L'\r'))
		line[--length] = L'\0';
	LogFStatic(L"%s", line);
}

// --install-endpoint {guid} [--install-mode lfx-gfx|sfx-mfx|sfx-efx]
//                           [--no-original-apo] [--asio-entry] [--asio-float64] [--asio-allow-resampling] [--asio-input-reserve]
//                           [--asio-inputs {recording-endpoint-guid}|none]
//                           [--asio-loopback off|before|after]
//                           [--receive] [--allow-silent] [--no-test]
// --uninstall-endpoint {guid}
//
// The dialog's OK for one endpoint, without the dialog: the same
// DeviceAPOInfo::install / uninstall, and after an install the same device
// test the dialog runs (DeviceTestThread: restart the audio service, open a
// stream on the endpoint, wait for the APO to report Initialize through the
// test pipe, fall back through the install modes when it does not). Exit 0
// means the APO was seen alive on the endpoint. For the capture gate in CI,
// which needs the product's own install path on a real endpoint, and for a
// support session over a terminal. Elevation is required, as for the dialog.
int runEndpointCommand(QApplication& app, bool install)
{
	ConsoleAttachment console;
	const QStringList args = app.arguments();
	const QString flag = install ? QStringLiteral("--install-endpoint") : QStringLiteral("--uninstall-endpoint");
	const int flagIndex = args.indexOf(flag);
	if (flagIndex < 0 || flagIndex + 1 >= args.size())
	{
		say(L"usage: DeviceSelector %s {endpoint-guid} [--install-mode lfx-gfx|sfx-mfx|sfx-efx] [--no-original-apo] [--asio-entry] [--asio-float64] [--asio-allow-resampling] [--asio-input-reserve] [--asio-inputs {guid}|none] [--asio-loopback off|before|after] [--receive] [--allow-silent] [--no-test]\n", reinterpret_cast<const wchar_t*>(flag.utf16()));
		return 2;
	}
	const std::wstring guid = args[flagIndex + 1].toStdWString();

	std::shared_ptr<DeviceAPOInfo> info = std::make_shared<DeviceAPOInfo>();
	try
	{
		if (!info->load(guid))
		{
			say(L"endpoint %s is not present\n", guid.c_str());
			return 2;
		}
	}
	catch (const RegistryError& e)
	{
		say(L"could not read endpoint %s: %s\n", guid.c_str(), e.getMessage().c_str());
		return 1;
	}
	say(L"%s %s: %hs, %hs\n", info->getConnectionName().c_str(), info->getDeviceName().c_str(),
		info->isInput() ? "capture" : "playback", info->isInstalled() ? "installed" : "not installed");

	DeviceAPOInfo::InstallState& state = info->getSelectedInstallState();
	const int modeIndex = args.indexOf(QStringLiteral("--install-mode"));
	if (modeIndex >= 0 && modeIndex + 1 < args.size())
	{
		const QString mode = args[modeIndex + 1].toLower();
		if (mode == QLatin1String("lfx-gfx"))
			state.installMode = DeviceAPOInfo::INSTALL_LFX_GFX;
		else if (mode == QLatin1String("sfx-mfx"))
			state.installMode = DeviceAPOInfo::INSTALL_SFX_MFX;
		else if (mode == QLatin1String("sfx-efx"))
			state.installMode = DeviceAPOInfo::INSTALL_SFX_EFX;
		else
		{
			say(L"unknown install mode %s\n", reinterpret_cast<const wchar_t*>(mode.utf16()));
			return 2;
		}
		// A named mode is a decision; the test must not wander off it.
		state.autoAdjust = false;
	}
	if (args.contains(QStringLiteral("--no-original-apo")))
	{
		state.useOriginalAPOPreMix = false;
		state.useOriginalAPOPostMix = false;
	}
	// "Use in ASIO apps": the endpoint's entry in the ASIO driver list, the
	// dialog's checkbox. The entry keeps the options it already has; a new
	// one gets the defaults.
	// --exclusive-mode-eq is its first name, still accepted.
	// --asio-float64 turns on 64-bit float samples for that entry
	// (asio/EntryOptions.h); without the flag the entry keeps what it has.
	// --asio-allow-resampling keeps the device's rate and converts other app rates.
	// --asio-input-reserve keeps 50 ms more input queued with two devices.
	// --asio-loopback adds virtual inputs carrying output before or after the configuration.
	if (args.contains(QStringLiteral("--asio-entry")) || args.contains(QStringLiteral("--exclusive-mode-eq")))
		state.asioEntry = true;
	if (args.contains(QStringLiteral("--asio-float64")))
		state.asioEntryOptions.float64Samples = true;
	if (args.contains(QStringLiteral("--asio-allow-resampling")))
		state.asioEntryOptions.allowResampling = true;
	if (args.contains(QStringLiteral("--asio-input-reserve")))
		state.asioEntryOptions.inputReserve = true;
	// --asio-inputs {guid} offers that recording endpoint's channels as the
	// inputs of a playback endpoint's entry (#575), for a microphone on
	// another device than the DAC; --asio-inputs none takes them away.
	// Without the flag the entry keeps what it has.
	const int inputsIndex = args.indexOf(QStringLiteral("--asio-inputs"));
	if (install && inputsIndex >= 0)
	{
		const QString value = inputsIndex + 1 < args.size() ? args[inputsIndex + 1] : QString();
		static const QRegularExpression bracedGuid(QStringLiteral("^\\{[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}\\}$"));
		if (info->isInput())
		{
			say(L"--asio-inputs applies to playback endpoints\n");
			return 2;
		}
		if (value.toLower() == QLatin1String("none"))
			state.asioInputsFrom.clear();
		else if (bracedGuid.match(value).hasMatch())
			state.asioInputsFrom = value.toStdWString();
		else
		{
			say(L"--asio-inputs takes a recording endpoint's {guid} or none, not %s\n", reinterpret_cast<const wchar_t*>(value.utf16()));
			return 2;
		}
	}
	const int loopbackIndex = args.indexOf(QStringLiteral("--asio-loopback"));
	if (loopbackIndex >= 0)
	{
		if (loopbackIndex + 1 >= args.size())
		{
			say(L"--asio-loopback needs off, before or after\n");
			return 2;
		}
		const QString loopback = args[loopbackIndex + 1].toLower();
		if (loopback == QLatin1String("off"))
			state.asioEntryOptions.loopback = eapo::asio::loopbackNone;
		else if (loopback == QLatin1String("before"))
			state.asioEntryOptions.loopback = eapo::asio::loopbackBeforeConfig;
		else if (loopback == QLatin1String("after"))
			state.asioEntryOptions.loopback = eapo::asio::loopbackAfterConfig;
		else
		{
			say(L"unknown ASIO loopback mode %s\n", reinterpret_cast<const wchar_t*>(loopback.utf16()));
			return 2;
		}
	}
	if (install && args.contains(QStringLiteral("--allow-silent")))
	{
		if (info->isInput())
		{
			say(L"--allow-silent applies to playback endpoints\n");
			return 2;
		}
		state.allowSilentBufferModification = true;
	}
	if (install && args.contains(QStringLiteral("--receive")))
	{
		state.receiveFromEndpoints = true;
		state.allowSilentBufferModification = true;
		if (info->isInput() || !state.installPostMix)
		{
			say(L"--receive applies to playback endpoints with the post-mix stage\n");
			return 2;
		}
	}

	const DevicePlan plan = install ? planForHeadlessInstall(deviceFactsOf(*info)) : planFor(false, deviceFactsOf(*info));
	const auto applied = DeviceChange::apply({ { plan, info.get() } }, install
		? DeviceChange::Context::HeadlessInstall : DeviceChange::Context::HeadlessUninstall);
	const auto& changed = applied.devices.front();
	if (!changed.error.empty())
	{
		say(L"%s\n", changed.error.c_str());
		return 1;
	}
	if (!install && changed.action == DeviceAction::None)
	{
		say(L"nothing to uninstall\n");
		return 0;
	}
	say(L"%s\n", changed.report.toSummaryLine().c_str());
	if (applied.startResidentHost)
		say(L"%s\n", ResidentHostLauncher::ensureStarted().c_str());

	if (!install || args.contains(QStringLiteral("--no-test")))
	{
		// The change takes effect when the audio service rebuilds its
		// graph, which the device test would otherwise do.
		try
		{
			if (applied.restartAudio)
				WindowsServiceControl::restart(audioServiceName);
		}
		catch (const WindowsServiceError& e)
		{
			say(L"audio service restart failed: %s\n", e.getMessage().c_str());
			return 1;
		}
		return 0;
	}

	QVector<std::shared_ptr<DeviceAPOInfo>> devices;
	devices.append(info);
	DeviceTestThread thread(nullptr, devices);
	bool aborted = false;
	QObject::connect(&thread, &DeviceTestThread::log, [](const QString& message) {
		say(L"test: %s\n", reinterpret_cast<const wchar_t*>(plainText(message).utf16()));
	});
	QObject::connect(&thread, &DeviceTestThread::logError, [](const QString& message) {
		say(L"test error: %s\n", reinterpret_cast<const wchar_t*>(plainText(message).utf16()));
	});
	QObject::connect(&thread, &DeviceTestThread::showErrorDialog, [](const QString& message) {
		say(L"test error: %s\n", reinterpret_cast<const wchar_t*>(plainText(message).utf16()));
	});
	QObject::connect(&thread, &DeviceTestThread::abort, [&aborted](const QString& message, int) {
		aborted = true;
		say(L"test aborted: %s\n", reinterpret_cast<const wchar_t*>(plainText(message).utf16()));
	});
	QObject::connect(&thread, &DeviceTestThread::setItemStatus, [](const QString& deviceGuid, bool postMix, ItemStatusType status) {
		static const char* const names[] = {"waiting", "success", "warning", "error"};
		say(L"test status: %s %hs %hs\n", reinterpret_cast<const wchar_t*>(deviceGuid.utf16()), postMix ? "post-mix" : "pre-mix", names[static_cast<int>(status)]);
	});
	QEventLoop loop;
	QObject::connect(&thread, &DeviceTestThread::finished, &loop, &QEventLoop::quit);
	thread.start();
	loop.exec();
	thread.wait();

	const DeviceTestThread::Verdict verdict = thread.verdict();
	const bool ok = !aborted && verdict == DeviceTestThread::Verdict::Passed;
	if (!aborted && verdict == DeviceTestThread::Verdict::Incomplete)
		say(L"device test: the test stopped before it reached a verdict\n");
	say(L"device test: %hs\n", ok ? "the APO is alive on the endpoint" : "the APO did not come up on the endpoint");
	return ok ? 0 : 1;
}
}

int main(int argc, char* argv[])
{
	CrashHandler::install(L"DeviceSelector");
	int result = 0;

	// Before anything else, because this is the process that performs the APO
	// install and until now it wrote no log at all. A user reporting that
	// installing did nothing left behind an Editor.log with no mention of the
	// install, because the Editor was not the program that ran it.
	if (!Logging::useUserFile(L"DeviceSelector.log", true, false, false))
		Logging::useDefaultApoLog();
	QtAppBootstrap::installMessageHandler();

	// Shared bootstrap: anchors the plugin path (a security concern for this
	// elevated process) and, below, applies the language the user picked in
	// the Editor.
	QtAppBootstrap::addExecutableRelativePluginPath(true);

	QApplication app(argc, argv);
	QtAppBootstrap::addExecutableRelativePluginPath(true);

	// Language first, exactly like the live dialog: the Editor's language
	// choice from the registry, or the system locale when none was made. The
	// shot harness renders through the same translators, so the review
	// captures read in the user's language.
	QtAppBootstrap::applyUserLocale();
	QTranslator qtTranslator;
	QTranslator deviceSelectorTranslator;
	QtAppBootstrap::installTranslators(app, QStringLiteral("DeviceSelector"), qtTranslator, deviceSelectorTranslator);

	if (app.arguments().contains(QStringLiteral("--skin-shots")))
		return ScreenshotHarness::runSkinShots(app);

	if (app.arguments().contains(QStringLiteral("--diagnose")))
		return runDiagnose(app);

	if (app.arguments().contains(QStringLiteral("--install-endpoint")))
		return runEndpointCommand(app, true);

	if (app.arguments().contains(QStringLiteral("--uninstall-endpoint")))
		return runEndpointCommand(app, false);

	applyEditorTheme(app);

	if (app.arguments().contains("/u"))
	{
		// The sweep reports per-item failures and does not throw them; this
		// guard is for anything else, so an unattended /u always ends with an
		// exit code instead of a crash (audit #348 TD-02/TD-06).
		try
		{
			const bool uninstallResult = DeviceUninstallSweep::run([](const std::wstring& message) {
				// /u is unattended: stderr cannot block on a modal dialog.
				fwprintf(stderr, L"DeviceSelector /u: %ls\n", message.c_str());
			});
			if (!uninstallResult)
				result = -1;
		}
		catch (const std::exception& e)
		{
			fwprintf(stderr, L"DeviceSelector /u: %hs\n", e.what());
			result = -1;
		}

		try
		{
			VoicemeeterAPOInfo::ensureVoicemeeterClientRunning();
		}
		catch (const std::exception& e)
		{
			LogFStatic(L"Could not start the Voicemeeter client: %S", e.what());
		}
	}
	else
	{
		DeviceSelector dialog;
		dialog.show();
		result = app.exec();
	}

	return result;
}
