/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer forked from Equalizer APO.
	Copyright (C) 2014 Jonas Thedering (Equalizer APO)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/helpers/EditorSettingsStore.h"
#include <sstream>
#include <QDrag>
#include <QElapsedTimer>
#include <QCheckBox>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStringBuilder>
#include <QStyle>
#include <QScrollArea>
#include <QDir>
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

#include "Editor/analysis/AnalysisMetric.h"
#include "Editor/analysis/AnalysisPanelState.h"
#include "Editor/analysis/AnalysisViewController.h"
#include "services/settings/EditorSettings.h"
#include "services/registry/RegistryPaths.h"
#include "Editor/widgets/EqGraphView.h"
#include "Editor/widgets/SegmentedControl.h"
#include "Editor/widgets/StyleRefresh.h"
#include "Editor/widgets/UpdateToast.h"
#include "services/logging/Logging.h"
#include "audio/ChannelLayout.h"
#include "Editor/helpers/GUIChannelHelper.h"
#include "Editor/helpers/GUIHelper.h"
#include "version.h"
#include "FilterTable.h"
#include "MainWindow.h"
#include "Editor/MainWindowParts/OpenDocument.h"
#include "ui_MainWindow.h"
#ifdef Q_OS_WIN
#include "devices/DeviceAPOInfo.h"
#else
#include "devices/AbstractAPOInfo.h"
#include <memory>
#endif

using std::find;
using std::list;
using std::set;
using std::shared_ptr;
using std::string;
using std::stringstream;
using std::vector;
using std::wstring;


void MainWindow::instantModeEnabled(bool enabled)
{
	if (enabled)
	{
		forEachFilterTable([&](int, FilterTable* filterTable) {
			OpenDocument* document = documentForTable(filterTable);
			if (document != nullptr && !document->state.path().isEmpty())
				saveDocument(*document, DocumentSaveReason::CurrentPath);
		});
	}
}

void MainWindow::on_tabWidget_currentChanged(int index)
{
	updateDirtyStatus();
	updateUndoRedoActions();
	dismissRemovalNotice();
	startAnalysis();
}

void MainWindow::on_startFromComboBox_activated(int index)
{
	startAnalysis();
}

void MainWindow::on_analysisChannelComboBox_activated(int index)
{
	startAnalysis();
}

void MainWindow::on_resolutionSpinBox_valueChanged(int value)
{
	startAnalysis();
}

namespace
{
// Stored as words rather than as the enum's numbers, so a settings file stays
// readable and an enum that grows a member later cannot silently reinterpret an
// old value.
QString metricSettingName(AnalysisMetric metric)
{
	switch (metric)
	{
	case AnalysisMetric::PhaseDegrees:
		return QStringLiteral("phase");
	case AnalysisMetric::GroupDelayMs:
		return QStringLiteral("group-delay");
	case AnalysisMetric::MagnitudeDb:
		break;
	}
	return QStringLiteral("magnitude");
}

// Anything unrecognized falls back to magnitude, which is what an existing
// user's first launch has to look like.
AnalysisMetric metricFromSettingName(const QString& name)
{
	if (name == QStringLiteral("phase"))
		return AnalysisMetric::PhaseDegrees;
	if (name == QStringLiteral("group-delay"))
		return AnalysisMetric::GroupDelayMs;
	return AnalysisMetric::MagnitudeDb;
}

int metricIndex(AnalysisMetric metric)
{
	switch (metric)
	{
	case AnalysisMetric::PhaseDegrees:
		return 1;
	case AnalysisMetric::GroupDelayMs:
		return 2;
	case AnalysisMetric::MagnitudeDb:
		break;
	}
	return 0;
}

AnalysisMetric metricAtIndex(int index)
{
	switch (index)
	{
	case 1:
		return AnalysisMetric::PhaseDegrees;
	case 2:
		return AnalysisMetric::GroupDelayMs;
	default:
		return AnalysisMetric::MagnitudeDb;
	}
}
}

void MainWindow::setupAnalysisMetricControls()
{
	// Three abbreviations rather than three words: the control bar is capped at
	// analysisControlBarWidth and this control gets no label column, so the
	// cells have to carry the whole width themselves.
	ui->analysisMetricSegment->setLabels({tr("Mag"), tr("Phase"), tr("GD")});
	renameForStyle(ui->includeBaseDelayCheckBox, QStringLiteral("AnalysisFormCheck"));
	ui->analysisMetricSegment->setToolTip(tr("What the graph shows: magnitude in dB, phase in degrees, or group delay in ms."));
	ui->includeBaseDelayCheckBox->setToolTip(
		tr("The analyzer removes the configuration's bulk delay before measuring, so a filter's own phase is readable. "
		   "Switch this on to put that delay back into the reading."));

	QSettings settings(EditorSettingsStore::path(EDITOR_REGPATH), QSettings::NativeFormat);
	// One-time migration (audit #275 TD-01): these two keys used to be written
	// through a default-constructed QSettings, which lands in Qt's fallback
	// registry location instead of EDITOR_REGPATH. That store survived "Reset
	// all global preferences" and uninstall cleanup. Carry an old value over
	// once, then drop the stray store's copy.
	if (!skinPersistenceSuppressed)
	{
		QSettings legacy;
		for (const char* key : {EditorSettings::Keys::AnalysisViewMetric,
		                        EditorSettings::Keys::AnalysisIncludeLatency})
		{
			const QLatin1String keyString(key);
			if (legacy.contains(keyString))
			{
				if (!settings.contains(keyString))
					settings.setValue(keyString, legacy.value(keyString));
				legacy.remove(keyString);
			}
		}
	}
	const AnalysisMetric metric = metricFromSettingName(
		settings.value(QLatin1String(EditorSettings::Keys::AnalysisViewMetric)).toString());
	const bool includeLatency = settings.value(
		QLatin1String(EditorSettings::Keys::AnalysisIncludeLatency), false).toBool();

	ui->analysisMetricSegment->setCurrentIndex(metricIndex(metric));
	ui->includeBaseDelayCheckBox->setChecked(includeLatency);
	if (eqGraphView != nullptr)
	{
		eqGraphView->setMetric(metric);
		eqGraphView->setIncludeLatency(includeLatency);
	}
	// The base-delay option only means anything where the delay shows: it
	// cannot change a magnitude. The choice is still remembered while hidden.
	ui->includeBaseDelayCheckBox->setVisible(metric != AnalysisMetric::MagnitudeDb);

	connect(ui->analysisMetricSegment, &SegmentedControl::currentIndexChanged, this, [this](int index) {
		const AnalysisMetric chosen = metricAtIndex(index);
		if (eqGraphView != nullptr)
			eqGraphView->setMetric(chosen);
		// The row comes and goes with the reading; the dock's height goes
		// with it, so magnitude does not inherit a band the row left behind.
		const int dockExtra = analysisDockExtra();
		ui->includeBaseDelayCheckBox->setVisible(chosen != AnalysisMetric::MagnitudeDb);
		updateAnalysisDockFloor(dockExtra);
		if (!skinPersistenceSuppressed)
			QSettings(EditorSettingsStore::path(EDITOR_REGPATH), QSettings::NativeFormat)
			.setValue(QLatin1String(EditorSettings::Keys::AnalysisViewMetric), metricSettingName(chosen));
	});
	connect(ui->includeBaseDelayCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
		if (eqGraphView != nullptr)
			eqGraphView->setIncludeLatency(checked);
		if (!skinPersistenceSuppressed)
			QSettings(EditorSettingsStore::path(EDITOR_REGPATH), QSettings::NativeFormat)
			.setValue(QLatin1String(EditorSettings::Keys::AnalysisIncludeLatency), checked);
	});

	// A filter card can ask for a reading that makes its own filter legible.
	// Routed through the switch rather than straight to the graph: a graph
	// showing phase under a switch that still reads "Mag" would be a lie about
	// what the user is looking at, and the switch's own handler already does
	// the rest (the graph, the base-delay row, the stored preference).
	connect(AnalysisViewController::instance(), &AnalysisViewController::metricRequested,
		this, [this](AnalysisMetric metric) {
			ui->analysisMetricSegment->setCurrentIndex(metricIndex(metric));
		});
}

void MainWindow::updateAnalysisPanel()
{
	QElapsedTimer panelTimer;
	panelTimer.start();
	auto result = analysisThread->lockResult();
	const std::shared_ptr<const AnalysisResponse> response = result.response();

	// A line whose filter could not be set up rolled the whole load back. The
	// first such entry is the line that stopped the load.
	const ConfigLoadTraceEntry* setupError = nullptr;
	for (const ConfigLoadTraceEntry& entry : result.loadTrace())
	{
		if (entry.kind == ConfigLoadTraceEntry::Kind::SetupError)
		{
			setupError = &entry;
			break;
		}
	}

	AnalysisPanelFacts facts;
	if (setupError != nullptr)
	{
		facts.setupFailed = true;
		facts.setupErrorLine = setupError->line;
		facts.setupErrorFileName = QFileInfo(QString::fromStdWString(setupError->file)).fileName();
	}
	facts.errorText = result.errorText();
	facts.peakGain = result.peakGain();
	facts.processedFrames = static_cast<int>(result.processedFrames());
	facts.sampleRate = static_cast<int>(response->sampleRate);
	facts.latencyFrames = response->latencyFrames;
	facts.initializationTime = result.initializationTime();
	facts.processingTime = result.processingTime();
	const AnalysisPanelState panel = AnalysisPanelState::describe(facts);

	if (eqGraphView != nullptr)
		eqGraphView->setResponse(panel.clearGraph ? std::make_shared<AnalysisResponse>() : response,
			ui->analysisChannelComboBox->currentText());

	// Hand the engine's per-line load facts to every open tab whose file took
	// part in this load. A tab whose file was
	// not part of the analyzed chain receives an empty set, which clears any
	// stale facts from a previous device/config selection.
	{
		const std::vector<ConfigLoadTraceEntry>& trace = result.loadTrace();
		forEachFilterTable([&](int, FilterTable* filterTable) {
			if (filterTable->getConfigPath().isEmpty())
				return;
			const QString tabPath = QDir::toNativeSeparators(filterTable->getConfigPath());
			QVector<ConfigLoadTraceEntry> tabFacts;
			for (const ConfigLoadTraceEntry& entry : trace)
			{
				const QString entryPath = QDir::toNativeSeparators(QString::fromStdWString(entry.file));
				if (entryPath.compare(tabPath, Qt::CaseInsensitive) == 0)
					tabFacts.append(entry);
			}
			filterTable->setLoadTraceFacts(tabFacts);
		});
	}

	// The window-level notice. It stays until the user closes it or a result
	// without a setup error arrives; closing it does not stop the next result
	// that still has one from bringing it back.
	if (!panel.notice.isEmpty())
	{
		if (loadNotice == nullptr)
			loadNotice = new UpdateToast(centralWidget());
		loadNotice->showMessage(panel.notice, 0);
	}
	else if (loadNotice != nullptr)
	{
		loadNotice->hideMessage();
	}

	auto setSeverity = [](QLabel* label, AnalysisPanelState::Severity severity)
	{
		const char* name = AnalysisPanelState::severityName(severity);
		if (label->property("severity").toString() == QLatin1String(name))
			return;
		label->setProperty("severity", QString::fromLatin1(name));
		repolish(label);
	};

	ui->peakGainValueLabel->setToolTip(panel.peakToolTip);
	ui->peakGainValueLabel->setText(panel.peakText);
	setSeverity(ui->peakGainValueLabel, panel.peakSeverity);
	ui->latencyValueLabel->setText(panel.latencyText);
	if (panel.latencyToolTip)
		ui->latencyChip->setToolTip(*panel.latencyToolTip);
	ui->initTimeValueLabel->setText(panel.initializationText);
	ui->cpuUsageValueLabel->setText(panel.cpuText);
	setSeverity(ui->cpuUsageValueLabel, panel.cpuSeverity);

	if (analysisProbePanelUpdated)
		analysisProbePanelUpdated(result.initializationTime(), result.processingTime(),
			panelTimer.nsecsElapsed() / 1e6);
}


void MainWindow::startAnalysis()
{
	if (!ui->analysisDockWidget->isVisible())
		return;

	// Debounce slider drags, channel/resolution changes and tab switches. Saves
	// call executeStartAnalysis() directly because instant mode already coalesces
	// edits before writing. The worker abandons superseded requests between its
	// initialization and processing calls.
	static constexpr int kAnalysisDebounceMs = 120;
	if (analysisDebounceTimer == nullptr)
	{
		analysisDebounceTimer = new QTimer(this);
		analysisDebounceTimer->setSingleShot(true);
		connect(analysisDebounceTimer, &QTimer::timeout, this, &MainWindow::executeStartAnalysis);
	}
	analysisDebounceTimer->start(kAnalysisDebounceMs);
}

void MainWindow::executeStartAnalysis()
{
	if (!ui->analysisDockWidget->isVisible())
		return;

	shared_ptr<AbstractAPOInfo> selectedDevice;

	int channelMask;
	getDeviceAndChannelMask(&selectedDevice, &channelMask);

	if (selectedDevice != nullptr)
	{
		QString configPath;

		if (ui->startFromComboBox->currentIndex() == 1)
		{
			if (FilterTable* filterTable = currentFilterTable())
			{
				if (filterTable->getConfigPath().length() > 0)
					configPath = filterTable->getConfigPath();
			}
		}

		if (configPath.isEmpty())
			configPath = configDir.absoluteFilePath("config.txt");
		configPath = QDir::toNativeSeparators(configPath);

		if (analysisProbeParametersSet)
			analysisProbeParametersSet();
		analysisThread->setParameters(selectedDevice, channelMask, ui->analysisChannelComboBox->currentIndex(), configPath, ui->resolutionSpinBox->value());
	}
}

