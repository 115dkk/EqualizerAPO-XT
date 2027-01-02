/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Logic moved from Editor/guis/VSTPluginFilterGUI.cpp (Copyright (C) 2017
	Jonas Thedering) and its port in VSTCardEditor.cpp.
*/

#include "VSTPluginSession.h"

#include <optional>
#include <utility>

#include <QAbstractEventDispatcher>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QList>
#include <QLocale>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QStringList>
#include <QWidget>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "services/security/AudioEngineAccess.h"
#include "Editor/guis/VSTPluginFilterGUIDialog.h"
#include "Editor/widgets/cards/BackgroundProbe.h"
#include "Editor/vst/VstChunkScan.h"
#include "Editor/vst/VstPanelCall.h"
#include "Editor/vst/VstPanelCrashMarker.h"

using std::unordered_map;
using std::wstring;

namespace
{
// The sessions alive on the UI thread, for readBackEmbeddedPanels. The rows
// own their sessions directly, so nothing else can list them.
QList<VSTPluginSession*>& liveSessions()
{
	static QList<VSTPluginSession*> sessions;
	return sessions;
}
}

VSTPluginSession::VSTPluginSession(Row row, std::shared_ptr<VSTPluginLibrary> library, wstring chunkData,
	unordered_map<wstring, float> paramMap)
	: row(row), pluginLibrary(std::move(library)), currentChunkData(std::move(chunkData)),
	currentParamMap(std::move(paramMap))
{
	liveSessions().append(this);
	if (row == Row::Legacy)
	{
		connect(this, &VSTPluginSession::stateChanged, this, &VSTPluginSession::checkLibraryAccess);
		connect(this, &VSTPluginSession::automated, this, &VSTPluginSession::checkLibraryAccess);
		checkLibraryAccess();
	}
	skipAutomaticPanelOpen = VstPanelCrashMarker::takeLeftover(
		QString::fromStdWString(pluginLibrary->getLibPath()));
}

VSTPluginSession::~VSTPluginSession()
{
	liveSessions().removeOne(this);
	previewFeeder.stop();
	releasePanelProcessing();
	clearPanelMarker();
}

void VSTPluginSession::readBackEmbeddedPanels()
{
	// A copy: a row that stores its line can rebuild and take a session with
	// it, which the contains() check then skips.
	const QList<VSTPluginSession*> sessions = liveSessions();
	for (VSTPluginSession* session : sessions)
	{
		if (liveSessions().contains(session) && session->isEmbedded && session->effect != nullptr)
			session->readBack();
	}
}

const std::shared_ptr<VSTPluginLibrary>& VSTPluginSession::library() const
{
	return pluginLibrary;
}

VSTPluginInstance* VSTPluginSession::instance() const
{
	return effect.get();
}

const wstring& VSTPluginSession::chunkData() const
{
	return currentChunkData;
}

const unordered_map<wstring, float>& VSTPluginSession::paramMap() const
{
	return currentParamMap;
}

const VSTPluginSession::Status& VSTPluginSession::status() const
{
	return currentStatus;
}

bool VSTPluginSession::embedded() const
{
	return isEmbedded;
}

bool VSTPluginSession::autoApplyDialog() const
{
	return autoApply;
}

void VSTPluginSession::setAutoApplyDialog(bool value)
{
	autoApply = value;
}

bool VSTPluginSession::loading() const
{
	return currentStatus.loading;
}

void VSTPluginSession::initPlugin()
{
	if (effect != nullptr || loading())
		return;

	if (pluginLibrary->getLibPath().empty())
	{
		// The card shows a missing library as a state, not as text.
		currentStatus = Status();
		currentStatus.libraryMissing = true;
		currentStatus.critical = true;
		if (row == Row::Legacy)
			currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI", "No file selected.");
		emit statusChanged();
		finishPendingReplacement();
		return;
	}

	// Not behind the plug-in call guard, on purpose: VSTPluginLibrary::load holds
	// the library map's mutex and the library's own while the plug-in's entry
	// code runs. A structured exception caught above them unwinds without
	// releasing either, and every later load would wait for good. A fault while
	// loading ends the Editor, and its crash report names the plug-in
	// (audit #566 TD-90).
	applyLoadResult(PluginLoadQueue::loadNow(pluginLibrary, {currentChunkData, currentParamMap}));
}

void VSTPluginSession::requestPlugin()
{
	if (effect != nullptr || loading())
		return;

	if (pluginLibrary->getLibPath().empty())
	{
		initPlugin();
		finishLoad();
		return;
	}

	// A library this process holds already needs no file system work. Any
	// other, a missing one included, is judged and loaded on the loader
	// thread: telling whether the file is there reaches the file system,
	// which may be an unreachable share (audit #422 TD-04).
	if (!PluginLoadQueue::isPending(pluginLibrary.get()) && pluginLibrary->isLoadedNow())
	{
		initPlugin();
		finishLoad();
		return;
	}

	currentStatus = Status();
	currentStatus.loading = true;
	emit statusChanged();

	const unsigned generation = loadGeneration;
	QPointer<VSTPluginSession> guard(this);
	PluginLoadQueue::enqueue(pluginLibrary, {currentChunkData, currentParamMap}, [guard, generation](PluginLoadQueue::Result result) {
		if (guard.isNull() || guard->loadGeneration != generation)
			return;
		guard->currentStatus.loading = false;
		guard->applyLoadResult(std::move(result));
		guard->finishLoad();
	});
}

int VSTPluginSession::pendingLoads()
{
	return PluginLoadQueue::pendingCount();
}

bool VSTPluginSession::waitForPendingLoads(int timeoutMs)
{
	return PluginLoadQueue::waitForPendingLoads(timeoutMs);
}

void VSTPluginSession::applyLoadResult(PluginLoadQueue::Result load)
{
	const bool card = row == Row::Card;
	currentStatus = Status();
	effect = load.createInstance(pluginLibrary);
	loadedKey = std::move(load.key);
	const auto result = load.status;
	if (!AbstractLibrary::succeeded(result))
	{
		currentStatus.critical = true;

		switch (result)
		{
		case AbstractLibrary::InitializeResult::Loaded:
		case AbstractLibrary::InitializeResult::AlreadyLoaded:
			break;
		case AbstractLibrary::InitializeResult::FileNotFound:
			currentStatus.libraryMissing = true;
			if (!card)
				currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI", "File not found.");
			break;
		case AbstractLibrary::InitializeResult::LoadingFailed:
			setLoadFailed();
			break;
		case AbstractLibrary::InitializeResult::FunctionsMissing:
			currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI", "Library does not contain needed functions.");
			break;
		case AbstractLibrary::InitializeResult::WrongArchitecture:
		{
#ifdef _WIN64
			int bitDepth = 64;
#else
			int bitDepth = 32;
#endif
			currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI",
				"Library has the wrong architecture. Only %1-bit libraries are supported.").arg(bitDepth);
			break;
		}
		}
	}
	else
	{
		if (effect)
		{
			effect->setLanguage(QLocale().language() == QLocale::German ? 2 : 1);
			effect->setAutomateFunc([this]() { onAutomate(); });
			wstring name;
			pluginCallGuarded([&] { name = effect->getName(); });
			currentStatus.text = QString::fromStdWString(name);
		}
		else
		{
			currentStatus.critical = true;
			currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI", "Plugin crashed during initialization.");
		}
	}

	emit statusChanged();
	finishPendingReplacement();
}

bool VSTPluginSession::libraryDiffers(const QString& writtenPath) const
{
	return QString::fromStdWString(pluginLibrary->getLibPath()) != writtenPath;
}

void VSTPluginSession::replaceLibrary(const QString& writtenPath)
{
	// The embed option outlives the switch: the panel closes without an
	// embedStateChanged (the option stays on), and the new plug-in embeds
	// below, now or once its load lands.
	const bool keepEmbed = isEmbedded || intent.embedPending();
	applyEmbed(false);
	intent.replacementStarted();

	// A replacement that lands before the previous one finished compares
	// against the plug-in the row started from, not the one never loaded.
	if (!replacementPending)
	{
		replacementOldId = effect != nullptr ? effect->uniqueID() : 0;
		replacementOldFile = QFileInfo(QString::fromStdWString(pluginLibrary->getLibPath())).fileName();
	}
	effect.reset();
	// A read the old instance asked for is nobody's now.
	automatedRead = VSTAutomatedRead();
	replacementPending = true;

	QDir pluginsDir(QString::fromStdWString(VSTPluginLibrary::getDefaultPluginPath()));
	QString path = writtenPath;
	if (path.length() > 0)
		path = QDir::toNativeSeparators(QFileInfo(pluginsDir, writtenPath).absoluteFilePath());
	pluginLibrary = VSTPluginLibrary::getInstance(path.toStdWString());
	if (row == Row::Legacy)
		checkLibraryAccess();
	loadGeneration++;
	currentStatus = Status();
	requestPlugin();
	if (keepEmbed)
		requestEmbed(true);
}

void VSTPluginSession::finishLoad()
{
	// First: the row's answer may negotiate with the instance and lose it, and
	// what it decides belongs to the line stored below.
	if (std::exchange(newPluginLanded, false) && effect != nullptr)
		emit newPluginLoaded(effect->defaultBusWidths());
	const VSTPanelIntent::Completion done = intent.loadFinished(effect != nullptr);
	if (done.storeLine)
		emit stateChanged();
	emit loadFinished();
	if (done.embed)
		requestEmbed(true);
	else if (done.dropEmbed)
		emit embedStateChanged();
	QWidget* dialogParent = pendingDialogParent;
	pendingDialogParent = nullptr;
	if (done.openDialogUnlessEmbedded && effect != nullptr && !isEmbedded && dialogParent != nullptr)
		openDialog(dialogParent);
}

void VSTPluginSession::setEmbedHost(QWidget* host, std::function<void(bool shown)> showHost)
{
	embedHost = host;
	showEmbedHost = std::move(showHost);
}

void VSTPluginSession::requestEmbed(bool enable)
{
	if (enable && skipAutomaticPanelOpen)
	{
		skipAutomaticPanelOpen = false;
		intent.dropEmbed();
		reportSkippedPanelRestore();
		emit embedStateChanged();
		return;
	}
	if (!enable)
		intent.dropEmbed();
	else if (effect == nullptr)
	{
		requestPlugin();
		if (loading())
		{
			// The saved embed preference holds while the library loads.
			intent.parkEmbed();
			emit embedStateChanged();
			return;
		}
	}
	applyEmbed(enable && effect != nullptr);
	emit embedStateChanged();
}

bool VSTPluginSession::embedPending() const
{
	return intent.embedPending();
}

bool VSTPluginSession::requestPanel(QWidget* dialogParent)
{
	// A card action after recovery is an explicit retry, not the saved
	// automatic restore that must be skipped once.
	skipAutomaticPanelOpen = false;
	// The panel is already on screen inside the row; opening the dialog on
	// top would steal the embedded view's window (startEditing recreates the
	// view for the dialog and the row would keep showing nothing).
	if (isEmbedded)
		return false;

	if (effect == nullptr)
	{
		// Parked before the request: a load that completes at once opens the
		// dialog from finishLoad.
		intent.parkDialog();
		pendingDialogParent = dialogParent;
		requestPlugin();
		return true;
	}

	openDialog(dialogParent);
	return false;
}

void VSTPluginSession::applyEmbed(bool enable)
{
	if (enable == isEmbedded)
		return;
	// The host is shown before the panel embeds into it, and hidden again
	// when embedding failed (reported through the status).
	if (showEmbedHost)
		showEmbedHost(enable);
	if (!setEmbedded(enable, embedHost) && showEmbedHost)
		showEmbedHost(false);
}

void VSTPluginSession::finishPendingReplacement()
{
	if (!replacementPending)
		return;
	replacementPending = false;
	if (effect == nullptr || replacementOldId == 0 || effect->uniqueID() != replacementOldId)
	{
		currentChunkData.clear();
		currentParamMap.clear();
		// The load was judged with the settings of the plug-in this one replaces.
		// What the panel will restore is the empty state: if this plug-in already
		// faulted with it, stop here, before a panel prepares it again. The
		// instance is alive and nothing borrows it yet, so it is destroyed normally.
		const vst::FaultKey emptyState = loadedKey.withState({currentChunkData, currentParamMap});
		if (effect != nullptr && emptyState.quarantined())
		{
			effect.reset();
			setLoadFailed();
			emit statusChanged();
		}
		if (effect != nullptr)
			effect->setFaultKey(emptyState);
		const QString newFile = QFileInfo(QString::fromStdWString(pluginLibrary->getLibPath())).fileName();
		newPluginLanded = effect != nullptr
			&& (replacementOldId != 0 || newFile.compare(replacementOldFile, Qt::CaseInsensitive) != 0);
	}
	replacementOldId = 0;
	replacementOldFile.clear();
}

void VSTPluginSession::openDialog(QWidget* dialogParent)
{
	if (effect == nullptr)
		return;

	const bool feed = previewFeeder.open();
	vst::PanelProcessFormat format;
	if (feed)
		format.sampleRate = previewFeeder.sampleRate();
	format.maxBlockFrames = PanelFeedEngine::maxBlockFrames;

	markPanelOpen();
	[[maybe_unused]] const auto markerCleanup = qScopeGuard([this]() { clearPanelMarker(); });
	std::optional<VSTPluginFilterGUIDialog> dialog;
	[[maybe_unused]] const auto dialogCleanup = qScopeGuard([this]() { activeDialog = nullptr; });
	const auto result = vst::openPanel(*effect, format, {
		[&] {
			writingState = true;
			effect->writeToEffect(currentChunkData, currentParamMap);
			writingState = false;
			readback.captureSemanticBaseline(*effect);
		},
		[&] {
			dialog.emplace(dialogParent, effect.get(), autoApply);
			activeDialog = &*dialog;
			return dialog->isEditorOpen();
		}}, panelProcessing);
	writingState = false;
	if (result.ending != vst::PanelOpenResult::Ending::Opened)
	{
		// Same report as a failed embed, instead of an empty dialog.
		previewFeeder.stop();
		reportPanelCrash();
		return;
	}
	if (feed && result.prepared)
	{
		previewFeeder.attach(effect.get());
		if (endIfDetached())
			return;
	}
	else
		previewFeeder.stop();
	connect(dialog->getApplyButton(), &QPushButton::pressed, this, &VSTPluginSession::applyDialog);
	connect(dialog->getAutoApplyCheckBox(), &QCheckBox::toggled, this, &VSTPluginSession::setAutoApplyDialog);
	connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock,
		this, &VSTPluginSession::onIdle);

	// OK and Apply store the state only when it moved, like the read-back.
	const bool accepted = dialog->exec() == QDialog::Accepted;
	// With auto apply on, an edit is stored as it is made, whichever way the
	// dialog closes afterwards. The read an automate call asked for may still
	// be waiting for its turn when the dialog closes; it is made here.
	const bool automateWaiting = autoApply && automatedRead.readWanted();
	automatedRead.readTaken();
	if (accepted)
		readBack(true);
	else if (automateWaiting)
		readAndStoreState(true);
	disconnect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock,
		this, &VSTPluginSession::onIdle);
	previewFeeder.stop();
	releasePanelProcessing();
	if (endIfDetached())
		return;
	activeDialog = nullptr;
	dialog.reset();
	endIfDetached();
}

bool VSTPluginSession::setEmbedded(bool enable, QWidget* host)
{
	if (effect == nullptr)
		enable = false;
	if (enable == isEmbedded)
		return isEmbedded;

	isEmbedded = enable;
	bool stateStoredOnClose = false;
	if (enable)
	{
		// Before embedPlugin()'s startEditing, for the same deactivation
		// contract as the dialog path.
		const bool feed = previewFeeder.open();
		vst::PanelProcessFormat format;
		if (feed)
			format.sampleRate = previewFeeder.sampleRate();
		format.maxBlockFrames = PanelFeedEngine::maxBlockFrames;
		markPanelOpen();

		const auto result = vst::openPanel(*effect, format, {
			[&] {
				writingState = true;
				effect->writeToEffect(currentChunkData, currentParamMap);
				writingState = false;
				readback.captureSemanticBaseline(*effect);
			},
			[&] { return embedPlugin(host); }}, panelProcessing);
		writingState = false;
		if (result.ending == vst::PanelOpenResult::Ending::Opened)
		{
			if (feed && result.prepared)
			{
				previewFeeder.attach(effect.get());
				if (endIfDetached())
					return false;
			}
			else
				previewFeeder.stop();
			// Moving to a display with another scale changes the top-level
			// window's device pixel ratio; eventFilter re-scales the panel.
			embeddedScale = host->devicePixelRatioF();
			scaleWatchWindow = host->window();
			scaleWatchWindow->installEventFilter(this);
			effect->setSizeWindowFunc([this](int width, int height) {
				if (isEmbedded)
					emit sizeRequested(width, height);
			});
			connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock,
				this, &VSTPluginSession::onIdle);
		}
		else
		{
			previewFeeder.stop();
			isEmbedded = false;
			clearPanelMarker();
			reportPanelCrash();
		}
	}
	else
	{
		previewFeeder.stop();
		if (scaleWatchWindow)
			scaleWatchWindow->removeEventFilter(this);
		scaleWatchWindow = nullptr;
		if (effect != nullptr)
		{
			stateStoredOnClose = readAndStoreState(false, true, false);
			if (!effect)
				return false;
			releasePanelProcessing();
			effect->stopEditingSafely();
			effect->setSizeWindowFunc(nullptr);
		}
		clearPanelMarker();
		disconnect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock,
			this, &VSTPluginSession::onIdle);
		endIfDetached();
	}
	const bool result = isEmbedded;
	if (stateStoredOnClose)
		emit stateChanged();
	return result;
}

bool VSTPluginSession::eventFilter(QObject* watched, QEvent* event)
{
	if (event->type() == QEvent::DevicePixelRatioChange && watched == scaleWatchWindow.data()
		&& isEmbedded && effect != nullptr)
	{
		// The window's own ratio: the event reports its change, while the
		// embedded native child may not have taken the new screen yet.
		const double scale = scaleWatchWindow->devicePixelRatioF();
		if (!qFuzzyCompare(scale, embeddedScale))
		{
			embeddedScale = scale;
			// The plug-in lays out again and asks for its new size through
			// sizeRequested.
			vstPanelCallGuarded([&] { return effect->setEditorScale(scale); });
		}
	}
	return QObject::eventFilter(watched, event);
}

void VSTPluginSession::checkLibraryAccess()
{
	const auto path = pluginLibrary->getLibPath();
	libraryAccess.check(this, QString::fromStdWString(path),
		[path] { return AudioEngineAccess::isReadableByAudioEngine(path); },
		[this] { emit libraryPermissionWarningChanged(); });
}

QString VSTPluginSession::libraryPermissionWarning() const
{
	if (!libraryAccess.unreadable())
		return QString();
	return QCoreApplication::translate("VSTPluginFilterGUI",
		"The library is not readable by the audio service.\nChange the file permissions or copy the file to the VSTPlugins directory.");
}

// Evaluated from the saved plug-in state alone, never gated on a loaded
// instance: gated on one, the warning appeared when a panel opened and
// silently vanished on the next row rebuild, while the files stayed
// unreadable for the audio service - a real problem reading as a false
// alarm.
QString VSTPluginSession::chunkPermissionWarning()
{
	const bool answered = chunkWarningKnown && chunkWarningChunk == currentChunkData;
	if (!answered && !(chunkScanRunning && chunkScanChunk == currentChunkData))
	{
		// The scan tests existence and access for every path in the chunk,
		// which blocked the UI thread for the network timeout on a
		// disconnected drive (audit #467 TD-59). The delivery runs only while
		// this session exists (BackgroundProbe checks its context).
		const std::wstring chunk = currentChunkData;
		chunkScanChunk = chunk;
		chunkScanRunning = true;
		BackgroundProbe::runFor(BackgroundProbe::Kind::File, this,
			[chunk]() { return vstChunkUnreadablePaths(chunk); },
			[this, chunk](const QStringList& files) {
				if (chunk == chunkScanChunk)
					chunkScanRunning = false;
				// The chunk changed while the scan ran: the answer is no one's.
				if (chunk != currentChunkData)
					return;
				chunkWarningChunk = chunk;
				chunkWarningKnown = true;
				chunkWarning = files.isEmpty() ? QString()
					: QCoreApplication::translate("VSTPluginFilterGUI", "The plugin seemingly accesses these files not readable by the audio service:\n"
						"%0\n"
						"Change the file permissions or copy the files to the config directory.")
						.arg(files.join("\n"));
				emit chunkPermissionWarningChanged();
			});
	}
	// Until the new answer lands the last one stays up, so a warning does
	// not blink off and on while the plug-in's state moves.
	return chunkWarning;
}

void VSTPluginSession::applyDialog()
{
	readBack();
}

void VSTPluginSession::onIdle()
{
	if (effect == nullptr || endIfDetached())
		return;

	if (!pluginCallGuarded([&] { effect->doIdle(); }))
		return;

	if (isEmbedded || autoApply)
	{
		const qint64 sinceLastRead = lastReadTimer.isValid() ? lastReadTimer.elapsed() : -1;
		if (automatedRead.readDue(sinceLastRead))
		{
			// Whatever this needs of the session happens before the read: its
			// signal has the row store its line, and a row that does can
			// rebuild and take the session with it.
			automatedRead.readTaken();
			lastReadTimer.restart();
			readAndStoreState(true);
		}
		else if (sinceLastRead < 0 || sinceLastRead > 1000)
			readBack();
	}
}

void VSTPluginSession::readBack(bool forceRawState)
{
	lastReadTimer.restart();
	readAndStoreState(false, forceRawState);
}

bool VSTPluginSession::readAndStoreState(bool automated, bool forceRawState, bool announce)
{
	if (!effect || endIfDetached())
		return false;
	// An automate call that arrives during these reads is the plug-in
	// answering them and asks for no further read (VSTAutomatedRead).
	automatedRead.stateReadStarted();
	const bool stored = readback.readAndStore(*effect, currentChunkData, currentParamMap, forceRawState);
	automatedRead.stateReadEnded();
	if (endIfDetached() || !stored)
		return false;
	effect->setFaultKey(loadedKey.withState({currentChunkData, currentParamMap}));
	if (announce)
	{
		if (automated)
			emit this->automated();
		else
			emit stateChanged();
	}
	return true;
}

void VSTPluginSession::onAutomate()
{
	// Some plug-ins (Kilohearts) call automate while the state is being
	// written to them. Nobody edited anything then, and a read in the middle
	// of the write could store a state that is only half applied; with the
	// panel embedded, or the dialog opened with auto apply on, that marked
	// the document unsaved as soon as the panel opened (#459).
	if (writingState)
		return;

	// The plug-in is in the middle of its own call here, and zDolbi makes
	// this call some nine hundred times a second with nothing changed. The
	// read waits for onIdle (VSTAutomatedRead).
	automatedRead.automateArrived();
}

bool VSTPluginSession::embedPlugin(QWidget* host)
{
	HWND hwnd = (HWND)host->winId();
	short width = 0, height = 0;
	// startEditing also fails without an exception (no view, attach
	// refused); unchecked, that embedded its 400x300 placeholder size as
	// an empty frame and reported the panel as open.
	const bool result = vstPanelCallGuarded([&]() {
		return effect->startEditing(hwnd, &width, &height, host->devicePixelRatioF());
	});
	if (result)
		host->setFixedSize(width, height);
	return result;
}

void VSTPluginSession::releasePanelProcessing()
{
	panelProcessing.reset();
}

void VSTPluginSession::markPanelOpen()
{
	if (panelMarkerOpen)
		return;
	markedPanelLibrary = QString::fromStdWString(pluginLibrary->getLibPath());
	VstPanelCrashMarker::markOpen(markedPanelLibrary);
	panelMarkerOpen = true;
}

void VSTPluginSession::clearPanelMarker()
{
	if (!panelMarkerOpen)
		return;
	VstPanelCrashMarker::markClosed(markedPanelLibrary);
	markedPanelLibrary.clear();
	panelMarkerOpen = false;
}

void VSTPluginSession::reportSkippedPanelRestore()
{
	currentStatus.critical = true;
	currentStatus.libraryMissing = false;
	currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI",
		"The Editor closed unexpectedly while this plug-in's panel was open, so the panel was not reopened. Open it again from the card.");
	emit statusChanged();
}

void VSTPluginSession::setLoadFailed()
{
	currentStatus = Status();
	currentStatus.critical = true;
	currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI", "Library could not be loaded.");
}

bool VSTPluginSession::endIfDetached()
{
	// audit #669 TD-90: the feeder, lease and dialog all borrow the wrapper.
	// Release them before dropping it, without reading or closing the plug-in.
	const bool watching = !scaleWatchWindow.isNull();
	if (!discardDetachedPanelInstance(effect, loadedKey, currentChunkData, currentParamMap, [this] {
		previewFeeder.stop();
		releasePanelProcessing();
		if (activeDialog)
			activeDialog->forgetDetachedInstance();
		if (scaleWatchWindow)
			scaleWatchWindow->removeEventFilter(this);
		scaleWatchWindow = nullptr;
		isEmbedded = false;
		disconnect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock,
			this, &VSTPluginSession::onIdle);
		clearPanelMarker();
	}))
		return false;
	automatedRead = VSTAutomatedRead();
	readback = VstPanelReadback();
	setLoadFailed();
	if (watching)
	{
		if (showEmbedHost)
			showEmbedHost(false);
		emit embedStateChanged();
	}
	emit statusChanged();
	return true;
}

void VSTPluginSession::reportPanelCrash()
{
	if (endIfDetached())
		return;
	currentStatus.critical = true;
	currentStatus.libraryMissing = false;
	currentStatus.text = QCoreApplication::translate("VSTPluginFilterGUI", "Plugin crashed when opening panel.");
	emit statusChanged();
}
