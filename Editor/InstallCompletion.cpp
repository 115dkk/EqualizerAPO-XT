/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "InstallCompletion.h"

#include <algorithm>

#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>

#include "import/LegacyMigration.h"
#include "platform/windows/ElevatedLaunch.h"
#include "platform/windows/Win32Error.h"
#include "platform/windows/WindowsPath.h"
#include "services/install/ApoRegistration.h"
#include "services/logging/Logging.h"
#include "services/logging/TaggedLogger.h"
#include "services/registry/RegistryPaths.h"
#include "services/registry/WindowsRegistry.h"
#include "services/security/AudioEngineAccess.h"
#include "services/update/VelopackBootstrap.h"

namespace
{
constexpr logging::TaggedLogger logLine(L"InstallCompletion");

constexpr wchar_t kInstallHook[] = L"--veloapp-install";
constexpr wchar_t kUpdatedHook[] = L"--veloapp-updated";

int runHook(winutil::ElevatedLauncher& launcher, std::vector<std::wstring> arguments)
{
	using Migration = EqAPO::Import::LegacyMigration;
	const std::wstring exePath = pathutil::exePath();
	if (exePath.empty())
	{
		logLine(L"ERR", L"GetModuleFileName failed (gle=%lu)", GetLastError());
		return E_FAIL;
	}

	Migration::Handoff details;
	const bool installs = std::any_of(arguments.begin(), arguments.end(),
		[](const std::wstring& argument) { return argument == kInstallHook || argument == kUpdatedHook; });
	// The preparation is the ordinary user's: an administrator token hands
	// nothing over, and the hook then works for its own account.
	if (installs && !AudioEngineAccess::isElevated())
	{
		details.outcome = Migration::prepareHookStep(pathutil::exeDirectory(), &details);
		logLine(L"INFO", L"Unelevated migration preparation: %s", details.outcome.c_str());
		details.localAppData = pathutil::environmentVariable(L"LOCALAPPDATA");
	}
	const int result = Migration::launchHookAndWait(launcher, exePath, std::move(arguments), details);
	if (result == 0)
		Migration::removeMigratedOriginals(pathutil::exeDirectory(), details, systemRegistry());
	return result;
}

// What runHook's result says about why it failed, in one line.
QString failureReason(int result)
{
	if (result == static_cast<int>(ApoRegistration::Result::DllNotFound))
		return QCoreApplication::translate("InstallCompletion", "EqualizerAPO.dll is missing from the installation folder. Run Setup again to restore it.");
	if (result == static_cast<int>(ApoRegistration::Result::RegistryFailed))
		return QCoreApplication::translate("InstallCompletion", "The settings of Equalizer APO could not be written to the registry.");
	if (HRESULT_FACILITY(result) == FACILITY_WIN32)
		return QString::fromStdWString(win32::errorMessage(HRESULT_CODE(result)));
	return QCoreApplication::translate("InstallCompletion", "An unexpected error occurred (0x%1).")
		.arg(static_cast<unsigned>(result), 8, 16, QLatin1Char('0'));
}

// Windows brings its approval window to the front only for a program whose
// own window is there, and the message that announced it stays painted until
// the work is done.
struct OwnedLauncher final : winutil::ElevatedLauncher
{
	explicit OwnedLauncher(HWND owner) : owner(owner) {}

	BOOL execute(SHELLEXECUTEINFOW& info) override
	{
		info.hwnd = owner;
		return ElevatedLauncher::execute(info);
	}

	DWORD wait(HANDLE process, DWORD timeout) override
	{
		for (;;)
		{
			const DWORD result = MsgWaitForMultipleObjectsEx(1, &process, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
			if (result != WAIT_OBJECT_0 + 1)
				return result;
			QCoreApplication::processEvents();
		}
	}

private:
	HWND owner;
};

// A new installation has no configuration folder until the preparation makes
// one, and the Editor opens without an approval too. A folder that is already
// named, an older Equalizer APO's included, is left as it is.
void prepareConfigurationFolder()
{
	if (AudioEngineAccess::isElevated())
		return;
	try
	{
		const IRegistry& registry = systemRegistry();
		if (!registry.keyExists(APP_REGPATH) || !registry.valueExists(APP_REGPATH, configPathValueName))
			EqAPO::Import::LegacyMigration::prepareHookStep(pathutil::exeDirectory());
	}
	catch (const RegistryError& e)
	{
		logLine(L"ERR", L"Could not prepare the configuration folder: %s", e.getMessage().c_str());
	}
}
}

int InstallCompletion::runHookElevated(std::vector<std::wstring> arguments)
{
	winutil::ElevatedLauncher launcher;
	return runHook(launcher, std::move(arguments));
}

int InstallCompletion::finish()
{
	return runHookElevated({kInstallHook});
}

InstallCompletion::Outcome InstallCompletion::offer(bool firstRun)
{
	if (!VelopackBootstrap::isVelopackInstall())
		return Outcome::NotNeeded;
	// A Setup started as administrator has finished it in its hook. Otherwise
	// the first start always does it: installing over an older copy leaves that
	// copy's registration in place while the new files lack Windows audio's access.
	const bool leftByHook = firstRun && !AudioEngineAccess::isElevated();
	if (!leftByHook && !ApoRegistration::installUnfinished(pathutil::exeDirectory()))
		return Outcome::NotNeeded;

	QMessageBox announcement(QMessageBox::Information, QCoreApplication::translate("InstallCompletion", "Finish the installation"),
		QCoreApplication::translate("InstallCompletion", "Equalizer APO still has to be registered with Windows audio. Press OK, then choose Yes when Windows asks whether to allow changes to your device."),
		QMessageBox::Ok | QMessageBox::Cancel);
	if (announcement.exec() != QMessageBox::Ok)
	{
		logLine(L"WARN", L"The user put off finishing the installation");
		prepareConfigurationFolder();
		return Outcome::Unfinished;
	}

	for (QAbstractButton* button : announcement.buttons())
		button->setEnabled(false);
	announcement.show();
	announcement.activateWindow();
	QCoreApplication::processEvents();
	OwnedLauncher launcher(reinterpret_cast<HWND>(announcement.winId()));
	const int result = runHook(launcher, {kInstallHook});
	announcement.hide();
	if (result == 0)
		return Outcome::Finished;

	QMessageBox failure(QMessageBox::Warning, QCoreApplication::translate("InstallCompletion", "The installation is not finished"), QString(), QMessageBox::Ok);
	if (result == ERROR_CANCELLED)
	{
		logLine(L"WARN", L"The approval to finish the installation was declined");
		failure.setText(QCoreApplication::translate("InstallCompletion", "Windows did not get your approval, so Equalizer APO is not applied to any sound yet. Open the Configuration Editor again to finish the installation."));
	}
	else
	{
		const QString reason = failureReason(result);
		logLine(L"ERR", L"The installation was not finished: %s (code 0x%08X)", reason.toStdWString().c_str(), static_cast<unsigned>(result));
		const QString log = QString::fromStdWString(Logging::currentPath());
		const QString link = QStringLiteral("<a href=\"%1\">%2</a>").arg(QUrl::fromLocalFile(log).toString(QUrl::FullyEncoded),
			QFileInfo(log).fileName().toHtmlEscaped());
		failure.setTextFormat(Qt::RichText);
		failure.setText(QCoreApplication::translate("InstallCompletion", "Equalizer APO could not be registered with Windows audio, so it is not applied to any sound yet.\n\nReason: %1\n\nOpen the Configuration Editor again to retry. Details are in %2.")
			.arg(reason.toHtmlEscaped(), link).replace(QLatin1Char('\n'), QStringLiteral("<br>")));
	}
	failure.exec();
	return Outcome::Unfinished;
}
