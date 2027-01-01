/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer forked from Equalizer APO.
	Copyright (C) 2014 Jonas Thedering (Equalizer APO)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <optional>
#include <sstream>
#include <QDrag>
#include <QElapsedTimer>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStringBuilder>
#include <QTimer>
#include <QScrollArea>
#include <QFileInfo>
#include <QFileDialog>
#include <QMessageBox>
#include <QProcess>
#include <QSettings>

#define WIN32_LEAN_AND_MEAN
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <shellapi.h>
#endif

#include "Editor/phone/PhoneLayout.h"
#include "Editor/phone/PhoneMessage.h"
#include "services/logging/Logging.h"
#include "services/diagnostics/CrashHandler.h"
#include "audio/ChannelLayout.h"
#include "Editor/helpers/GUIChannelHelper.h"
#include "Editor/helpers/GUIHelper.h"
#ifdef Q_OS_WIN
#include "Editor/helpers/SingleInstance.h"
#endif
#include "version.h"
#include "FilterTable.h"
#include "ConfigFileCodec.h"
#include "MainWindow.h"
#include "Editor/MainWindowParts/OpenDocument.h"
#include "ui_MainWindow.h"

using std::find;
using std::list;
using std::set;
using std::shared_ptr;
using std::string;
using std::stringstream;
using std::vector;
using std::wstring;


void MainWindow::load(QString path)
{
	path = QDir::toNativeSeparators(path);

	QStringList openPaths;
	forEachFilterTable([&](int, FilterTable* filterTable) {
		openPaths.append(filterTable->getConfigPath());
	});
	const int openIndex = DocumentPaths::findOpenDocument(openPaths, path);
	if (openIndex >= 0)
	{
		// On a phone the open files are a stack (MainWindow.Phone.cpp).
		if (PhoneLayout::active())
			phoneReturnTo(openIndex);
		else
			ui->tabWidget->setCurrentIndex(openIndex);
		return;
	}

	QElapsedTimer timer;
	timer.start();

#ifdef Q_OS_WIN
	CrashHandler::setBreadcrumb(L"opening file " + path.toStdWString());
#endif
	ConfigFileCodec::ReadResult readResult = ConfigFileCodec::readConfig(path);
	if (!readResult.ok)
	{
		PhoneMessage::critical(this, tr("Error"), tr("Error while reading configuration file: %0").arg(readResult.errorMessage));
		return;
	}

	QList<QString> lines = readResult.lines;

	QFileInfo fileInfo(path);
	FilterTable* filterTable = addTab(fileInfo.fileName(), QDir::toNativeSeparators(fileInfo.absoluteFilePath()), path, lines);

	connect(filterTable, SIGNAL(linesChanged()), this, SLOT(linesChanged()));

	TraceF(L"Loading took %.1f ms", timer.nsecsElapsed() / 1e6);

	ui->tabWidget->setCurrentIndex(ui->tabWidget->count() - 1);
	updateDirtyStatus();

	RecentFiles::remember(recentFiles, path);
	updateRecentFiles();
}

#ifdef Q_OS_WIN
void MainWindow::acceptForwardedLaunches()
{
	forwardedLaunchWindow = winId();
	SingleInstance::markWindow(reinterpret_cast<HWND>(forwardedLaunchWindow));
}

bool MainWindow::takeForwardedLaunch(void* message, qintptr* result)
{
	const MSG* msg = static_cast<const MSG*>(message);
	if (forwardedLaunchWindow == 0 || msg->message != WM_COPYDATA)
		return false;
	const std::optional<QStringList> arguments =
		SingleInstance::decodeArguments(reinterpret_cast<const COPYDATASTRUCT*>(msg->lParam));
	if (!arguments)
		return false;

	// The sender waits inside SendMessage; open the files after answering.
	const QStringList files = SingleInstance::launchFiles(*arguments);
	QTimer::singleShot(0, this, [this, files]() {
		if (isMinimized())
			setWindowState(windowState() & ~Qt::WindowMinimized);
		show();
		raise();
		activateWindow();
		// The second start passed its foreground right on to this process.
		SetForegroundWindow(reinterpret_cast<HWND>(winId()));
		// Read against the configuration folder, as main() reads a first
		// start's files.
		for (const QString& file : files)
			load(configDir.absoluteFilePath(file));
	});
	*result = TRUE;
	return true;
}
#endif

void MainWindow::followImportedFiles(const QVector<EqAPO::Import::PlacedFile>& placed)
{
	QStringList openPaths;
	QList<FilterTable*> tables;
	forEachFilterTable([&](int, FilterTable* filterTable) {
		openPaths.append(filterTable->getConfigPath());
		tables.append(filterTable);
	});
	const QStringList targets = DocumentPaths::followImport(openPaths, placed);
	bool moved = false;
	for (int i = 0; i < targets.size(); ++i)
	{
		OpenDocument* document = documentForTable(tables[i]);
		if (targets[i].isEmpty() || document == nullptr)
			continue;
		TraceF(L"Import moved the open %s to %s", openPaths[i].toStdWString().c_str(),
			targets[i].toStdWString().c_str());
		document->state.movedTo(QFileInfo(targets[i]).fileName(), targets[i]);
		showDocumentTitle(*document);
		// The rows resolved their relative files from the original's folder.
		tables[i]->updateGuis();
		RecentFiles::remember(recentFiles, targets[i]);
		moved = true;
	}
	if (!moved)
		return;
	updateRecentFiles();
	updateDirtyStatus();
	startAnalysis();
}

DocumentSaveTransition MainWindow::saveDocument(OpenDocument& document,
	DocumentSaveReason reason, const QString& newPath)
{
	if (analysisProbeSaveStarted)
		analysisProbeSaveStarted();

	QElapsedTimer timer;
	timer.start();

	const QString path = DocumentSaveCore::targetPath(document.state, reason, newPath);
	const ConfigFileCodec::WriteResult writeResult = ConfigFileCodec::writeConfig(
		path, document.table->getLines());
	DocumentWriteResult coreWriteResult;
	coreWriteResult.opened = writeResult.opened;
	coreWriteResult.errorMessage = writeResult.errorMessage;
	const DocumentSaveTransition transition = DocumentSaveCore::transition(
		document.state, reason, newPath, coreWriteResult);

	if (transition.failure == DocumentSaveFailure::WriteError)
	{
		PhoneMessage::critical(this, tr("Error"),
			tr("Error while writing configuration file: %0").arg(transition.errorMessage));
	}
	else
	{
		// Path and size: a report that a save did not stick can then tell a write
		// that never ran from one that wrote other lines than expected (#459).
		TraceF(L"Saved %s (%lu bytes) in %.1f ms", path.toStdWString().c_str(),
			writeResult.bytesWritten, timer.nsecsElapsed() / 1e6);

	}

	if (document.state.title() != transition.title || document.state.path() != transition.path)
		document.state.savedAs(transition.title, transition.path);
	document.state.setDirty(transition.dirty);
	showDocumentTitle(document);
	updateDirtyStatus();

	// After the state above: executeStartAnalysis reads the document's path
	// when the analysis starts from this file, so a Save As has to have its
	// new path in place first or the graph analyses the old file (audit #467
	// TD-44). Other UI controls still use startAnalysis() to coalesce their
	// changes.
	if (transition.restartAnalysis)
	{
		if (analysisDebounceTimer != nullptr)
			analysisDebounceTimer->stop();
		executeStartAnalysis();
	}
	return transition;
}

void MainWindow::flushPendingInstantSave(int tabIndex)
{
	OpenDocument* document = documentForTab(tabIndex);
	if (document == nullptr || !document->saveTimer.isActive())
		return;
	document->saveTimer.stop();
	if (!document->state.path().isEmpty())
		saveDocument(*document, DocumentSaveReason::InstantModeFlush);
	else
		updateDirtyStatus();
}

bool MainWindow::isEmpty()
{
	return ui->tabWidget->count() == 0;
}

bool MainWindow::shouldRestart()
{
	return restart;
}

void MainWindow::closeEvent(QCloseEvent* event)
{
	bool canceled = false;
	for (int i = 0; i < ui->tabWidget->count(); i++)
	{
		if (!askForClose(i))
		{
			canceled = true;
			break;
		}
	}

	if (canceled)
	{
		event->ignore();
		restart = false;
		// A probe stays read-only even if its close or restart is cancelled.
		if (!skinPersistenceSuppressed)
		{
			noSavePreferences = false;
			noSaveFilePreferences = false;
		}
	}
	else
	{
		savePreferences();
	}
}
