/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer forked from Equalizer APO.
	Copyright (C) 2014 Jonas Thedering (Equalizer APO)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <sstream>
#include <QDrag>
#include <QElapsedTimer>
#include <QLabel>
#include <QMimeData>
#include <QStyle>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStringBuilder>
#include <QScrollArea>
#include <QFileInfo>
#include <QFileDialog>
#include <QMessageBox>
#include <QProcess>
#include <QSettings>

#define WIN32_LEAN_AND_MEAN
#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

#include "services/logging/Logging.h"
#include "audio/ChannelLayout.h"
#include "services/audio/AudioFormatProbe.h"
#include "Editor/widgets/cards/BackgroundProbe.h"
#include "Editor/helpers/GUIChannelHelper.h"
#include "Editor/helpers/GUIHelper.h"
#include "Editor/phone/PhoneLayout.h"
#include "Editor/phone/PhoneScroll.h"
#include "Editor/widgets/DeviceFormatBadgeState.h"
#include "Editor/widgets/StyleRefresh.h"
#include "version.h"
#include "FilterTable.h"
#include "MainWindow.h"
#include "Editor/MainWindowParts/OpenDocument.h"
#include "ui_MainWindow.h"
#include "devices/AbstractAPOInfo.h"
#include <bit>
#include <memory>

using std::find;
using std::list;
using std::set;
using std::shared_ptr;
using std::string;
using std::stringstream;
using std::vector;
using std::wstring;


void MainWindow::deviceSelected(int index)
{
	shared_ptr<AbstractAPOInfo> apoInfo = deviceComboBox->itemData(index).value<shared_ptr<AbstractAPOInfo>>();
	if (apoInfo == nullptr)
		apoInfo = defaultOutputDevice;

	updateDeviceFormatBadge(apoInfo);

	channelConfigurationComboBox->clear();

	const QList<GUIChannelHelper::ChannelConfigurationInfo>& infos = GUIChannelHelper::getInstance()->getChannelConfigurationInfos();

	if (apoInfo != nullptr)
	{
		const GUIChannelHelper::ChannelConfigurationInfo* selectedInfo = nullptr;
		for (const GUIChannelHelper::ChannelConfigurationInfo& info : infos)
		{
			// A mask that names only the first channels (a wide ASIO
			// interface) is not that layout; the channel count says more.
			if (info.channelMask == static_cast<int>(apoInfo->getChannelMask())
				&& std::popcount(static_cast<unsigned>(info.channelMask)) == static_cast<int>(apoInfo->getChannelCount()))
			{
				selectedInfo = &info;
				break;
			}
		}

		if (selectedInfo != nullptr)
			channelConfigurationComboBox->addItem(tr("From device (%1)").arg(selectedInfo->name), 0);
		else if (apoInfo->getChannelCount() != 0)
			channelConfigurationComboBox->addItem(tr("From device (%1 channels)").arg(apoInfo->getChannelCount()), 0);
		else
			channelConfigurationComboBox->addItem(tr("From device (? channels)"), 0);
	}
	else
	{
		channelConfigurationComboBox->addItem(tr("From device (?)"), 0);
	}

	for (const GUIChannelHelper::ChannelConfigurationInfo& info : infos)
		channelConfigurationComboBox->addItem(info.name, info.channelMask);

	channelConfigurationSelected(channelConfigurationComboBox->currentIndex());
}

void MainWindow::channelConfigurationSelected(int index)
{
	shared_ptr<AbstractAPOInfo> selectedDevice;
	int channelMask;
	getDeviceAndChannelMask(&selectedDevice, &channelMask);

	forEachFilterTable([&](int, FilterTable* filterTable) {
		filterTable->updateDeviceAndChannelMask(selectedDevice, channelMask);
	});

	ui->analysisChannelComboBox->clear();

	if (selectedDevice != nullptr)
	{
		const ChannelLayout::AnalysisLayout layout = ChannelLayout::analysisLayout(
			selectedDevice->getChannelCount(), selectedDevice->getChannelMask(), channelMask);
		vector<wstring> channelNames = ChannelLayout::getChannelNames(layout.channelCount, layout.channelMask);
		for (const wstring& channelName : channelNames)
		{
			ui->analysisChannelComboBox->addItem(QString::fromStdWString(channelName));
		}
	}

	startAnalysis();
}


FilterTable* MainWindow::addTab(QString title, QString tooltip, QString configPath, QList<QString> lines)
{
	QElapsedTimer phaseTimer;
	phaseTimer.start();
	QScrollArea* scrollArea = new QScrollArea(ui->tabWidget);
	scrollArea->setWidgetResizable(true);
	FilterTable* filterTable = new FilterTable();
	connect(filterTable, &FilterTable::configOpenRequested,
		this, [this](const QString& path) { load(path); });
	connect(filterTable, &FilterTable::analysisUpdateRequested,
		this, [this]() { startAnalysis(); });
	// Deferred: the report comes from inside a row's click handler, and
	// following the import can rebuild that very table's rows.
	connect(filterTable, &FilterTable::filesImported,
		this, [this](const QVector<EqAPO::Import::PlacedFile>& placed) {
			QTimer::singleShot(0, this, [this, placed]() { followImportedFiles(placed); });
		});
	connect(filterTable, &FilterTable::linesRemoved,
		this, [this, filterTable](int count) { announceRemoval(filterTable, count); });
	scrollArea->setWidget(filterTable);
	filterTable->setAcceptDrops(true);
	filterTable->setFocusPolicy(Qt::StrongFocus);

	shared_ptr<AbstractAPOInfo> selectedDevice;
	int channelMask;
	getDeviceAndChannelMask(&selectedDevice, &channelMask);
	filterTable->updateDeviceAndChannelMask(selectedDevice, channelMask);
	filterTable->initialize(scrollArea, outputDevices, inputDevices);
	filterTable->setRenderMode(currentRenderMode);
	const qint64 setupNs = phaseTimer.nsecsElapsed();
	phaseTimer.start();

	// The document is registered before its tab exists: inserting the tab
	// fires currentChanged, whose dirty badge reads it.
	documents.push_back(std::make_unique<OpenDocument>(scrollArea, filterTable, DocumentState(title, tooltip)));
	OpenDocument* document = documents.back().get();
	filterTable->setConfigPathAccessor([this, filterTable]() {
		const OpenDocument* owner = documentForTable(filterTable);
		return owner != nullptr ? owner->state.path() : QString();
	});
	connect(&document->saveTimer, &QTimer::timeout, this, [this, document]() {
		// Re-resolve the document path on fire: Save As can run while the
		// debounce is pending.
		// A value still being typed into a field is not committed here, on
		// purpose: committing it would put a half-typed number on the audio
		// ("-1" on the way to "-12"). The field commits on Enter or when the
		// focus leaves it, and that commit starts its own debounce; closing a
		// tab or the window commits first (askForClose). The maintainer chose
		// this behaviour (audit #566, question 10).
		if (!document->state.path().isEmpty())
			saveDocument(*document, DocumentSaveReason::InstantModeFlush);
	});

	// Insert the still-empty scroll area into the tab widget BEFORE building
	// the rows. Adding it afterwards reparents the finished table under the
	// tab stack, and the app stylesheet then re-resolves against every card
	// widget a second time - over a second on a 300-row config. The insert
	// fires currentChanged for the first tab; its handlers (dirty badge,
	// debounced analysis kick) are the same ones every tab switch runs.
	int tabIndex = ui->tabWidget->addTab(scrollArea, document->state.tabText());
	ui->tabWidget->setTabToolTip(tabIndex, document->state.path());
	const qint64 insertNs = phaseTimer.nsecsElapsed();
	phaseTimer.start();

	filterTable->setLines(configPath, lines);
	syncPhoneTitle();
	// A finger pans the list (both ways in the legacy editor, whose rows are
	// wider than a phone) without pressing the controls it starts on.
	if (PhoneLayout::active())
	{
		PhoneScroll::enable(scrollArea->viewport());
		dressPhoneScrollBars(scrollArea);
		// The list paints its own background, so it is opaque, and Qt
		// scrolls it by moving what is already drawn and painting only the
		// strip it uncovers (QWidgetPrivate::moveRect moves opaque widgets
		// only). Transparent, every scroll step repainted the window, the tab
		// stack, the scroll area and every card in view under it: fourteen
		// times the viewport per step in the touch check. On a phone the move
		// also needs android/qt-patches/0001; without it every step repaints
		// the whole list, opaque or not. The palette's window colour is what
		// showed through (the phone gallery is unchanged).
		filterTable->setAutoFillBackground(true);
	}
	TraceF(L"addTab: setup %d, insert %d, setLines %d ms",
		int(setupNs / 1000000), int(insertNs / 1000000), int(phaseTimer.nsecsElapsed() / 1000000));

	return filterTable;
}

void MainWindow::updateDeviceFormatBadge(const shared_ptr<AbstractAPOInfo>& apoInfo)
{
#ifdef Q_OS_WIN
	if (deviceFormatBadge == nullptr)
		return;

	// A later selection supersedes a probe still running for an earlier one.
	const unsigned generation = ++deviceFormatGeneration;
	DeviceFormatFacts facts;
	facts.deviceSelected = apoInfo != nullptr;
	if (apoInfo != nullptr && apoInfo->kind() == AbstractAPOInfo::Kind::Asio)
	{
		// An ASIO target is not an endpoint: the format probe cannot reach it.
		// What is known is what the engine host published after the last stream.
		facts.asio = true;
		facts.asioSampleRate = apoInfo->getSampleRate();
		facts.asioChannelCount = apoInfo->getChannelCount();
		facts.asioDeviceName = QString::fromStdWString(apoInfo->getDeviceName());
	}
	else if (apoInfo != nullptr)
	{
		// The endpoint probe goes through COM and the audio service, which can
		// stall on a slow or unplugged device, so it runs off the UI thread
		// (audit #422 TD-04). Until the result arrives the badge keeps what it
		// shows for this same endpoint, and shows nothing for another one.
		const QString endpoint = QString::fromStdWString(apoInfo->getDeviceGuid());
		if (const std::optional<DeviceFormatBadgeState> pending =
			DeviceFormatBadgeState::whileProbing(deviceFormatEndpoint, endpoint))
		{
			applyDeviceFormatBadge(*pending);
			deviceFormatEndpoint.clear();
		}
		BackgroundProbe::runFor(this,
			[deviceGuid = apoInfo->getDeviceGuid(), input = apoInfo->isInput()]() { return AudioFormatProbe::probe(deviceGuid, input); },
			[this, generation, facts, endpoint](const AudioFormatProbe::Result& result) mutable {
				if (generation != deviceFormatGeneration)
					return;
				facts.probe = result;
				applyDeviceFormatBadge(DeviceFormatBadgeState::describe(facts));
				deviceFormatEndpoint = endpoint;
			});
		return;
	}
	applyDeviceFormatBadge(DeviceFormatBadgeState::describe(facts));
	deviceFormatEndpoint.clear();
#else
	Q_UNUSED(apoInfo);
	applyDeviceFormatBadge(DeviceFormatBadgeState{});
#endif
}

void MainWindow::applyDeviceFormatBadge(const DeviceFormatBadgeState& badge)
{
	if (!badge.visible)
	{
		deviceFormatBadge->setVisible(false);
		deviceFormatBadge->setText(QString());
		return;
	}

	deviceFormatBadge->setText(badge.text);
	deviceFormatBadge->setToolTip(badge.toolTip);
	deviceFormatBadge->setProperty("severity", badge.severity);
	repolish(deviceFormatBadge);
	deviceFormatBadge->setVisible(true);
}

void MainWindow::getDeviceAndChannelMask(shared_ptr<AbstractAPOInfo>* selectedDevice, int* channelMask)
{
	*selectedDevice = deviceComboBox->currentData().value<shared_ptr<AbstractAPOInfo>>();
	if (*selectedDevice == nullptr)
		*selectedDevice = defaultOutputDevice;

	*channelMask = channelConfigurationComboBox->currentData().toInt();
	if (*channelMask == 0 && selectedDevice->get() != nullptr)
	{
		*channelMask = (*selectedDevice)->getChannelMask();

		if (*channelMask == 0)
			*channelMask = ChannelLayout::getDefaultChannelMask((*selectedDevice)->getChannelCount());
	}
}

