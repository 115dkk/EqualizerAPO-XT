/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2015  Jonas Thedering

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

#pragma once

#include <functional>
#include "services/registry/RegistryPaths.h"
#include <memory>
#include <string>
#include <vector>
#include <QMainWindow>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfoList>
#include <QActionGroup>
#include <QTimer>

#include "FilterTable.h"
#include "devices/AbstractAPOInfo.h"
#ifdef _WIN32
#include "devices/DeviceAPOInfo.h"
#endif
#include "Editor/AnalysisThread.h"
#include "Editor/widgets/EqGraphView.h"
#include "services/registry/IRegistry.h"
#ifdef _WIN32
// RegistryError and the Windows registry spelling reach MainWindow.cpp and
// its parts through this header, as they did before it became portable.
#include "services/registry/WindowsRegistry.h"
#endif
#include "services/settings/EditorSettings.h"

namespace Ui {
class MainWindow;
}

namespace WindowFrameHitTest {
class ChildHitForwarder;
}

#ifdef Q_OS_WIN
namespace engineoptions {
enum class Option;
}
#endif

class QLabel;
class PhoneAppBar;
class PhoneGraphBar;
class ProcessingBanner;
class ProcessingControl;
class TitleBar;
class UpdateToast;
class UpdateSession;
struct DeviceFormatBadgeState;
enum class DocumentSaveReason;
enum class ManualCheckNotice;
struct DocumentSaveTransition;
struct OpenDocument;

// MainWindow's implementation is split across several translation units (all
// listed in Editor.pro SOURCES). When looking for a method, check the matching
// part file:
//   MainWindow.cpp                             - ctor/dtor, shared setup, doChecks
//   MainWindowParts/MainWindow.Analysis.cpp    - instant mode + analysis panel
//   MainWindowParts/MainWindow.Device.cpp      - device/channel selection + tabs
//   MainWindowParts/MainWindow.Edit.cpp        - cut/copy/paste edit actions
//   MainWindowParts/MainWindow.FileActions.cpp - open/save/recent menu actions
//   MainWindowParts/MainWindow.FileIO.cpp      - config load/save
//   MainWindowParts/MainWindow.Frame.cpp       - custom window chrome / title bar
//   MainWindowParts/MainWindow.Preferences.cpp - settings load/store
//   MainWindowParts/MainWindow.Probe.cpp       - the probe interface below
//   MainWindowParts/MainWindow.ViewActions.cpp - view/skin/reset actions
class MainWindow : public QMainWindow
{
	Q_OBJECT

public:
	// The analysis control bar's width cap beside a top/bottom graph, in
	// unscaled pixels. MainWindow.ui writes the same 280 (Designer takes no
	// constants) and names this constant beside it.
	static constexpr int analysisControlBarWidth = 280;

	// The translated name the Interface menu shows for a skin id; a roster id
	// with no name here is shown as its raw id. The skin gallery's replica of
	// the Interface menu asks the same table.
	static QString interfaceSkinName(const QString& id);

	explicit MainWindow(QDir configDir, UpdateSession* updateSession, QWidget* parent = 0,
		bool analysisLayoutTestMode = false);
	~MainWindow();
	void doChecks();
	void runDeviceSelector();
	void load(QString path);
#ifdef Q_OS_WIN
	// Makes this window the one a second Editor start hands its files to
	// (SingleInstance.h). Call after show(), once the window has its handle.
	void acceptForwardedLaunches();
#endif
	bool isEmpty();
	bool shouldRestart();
	void startAnalysis();
	// Builds the analysis graph's metric switch and its base-delay option,
	// restores both from settings, and wires them to the graph. Deliberately
	// does not touch the analysis thread: which quantity is on screen is a
	// display choice derived from the response already in hand.
	void setupAnalysisMetricControls();

	// The narrow interface the offscreen probes and the diagnostic sessions
	// use to reach inside the live window (Editor/MainWindowProbe.h). It
	// replaced their friend access to all of MainWindow (audit #422 TD-59).
	class Probe
	{
	public:
		// All injected probe state lives together (audit #467 TD-75).
		struct State
		{
			std::function<void()> saveStarted;
			std::function<void()> parametersSet;
			std::function<void(double, double, double)> panelUpdated;
			bool skinPersistenceSuppressed = false;
		};

		explicit Probe(MainWindow& owner);
		// A diagnostic session must not overwrite the user's window and per-file
		// preferences, even when it ends early.
		void suppressPreferenceWrites();
		FilterTable* currentFilterTable() const;
		QCheckBox* instantModeControl() const;
		QComboBox* deviceControl() const;
		// Timing hooks on the save -> analysis path: a save started, the
		// analysis worker was handed its parameters, the panel showed a result
		// (initialization, processing and panel time in milliseconds).
		void onSaveStarted(std::function<void()> hook);
		void onAnalysisParametersSet(std::function<void()> hook);
		void onAnalysisPanelUpdated(std::function<void(double, double, double)> hook);
		// The hidden skin-switch storm (Editor/diagnostics/SkinSwitchStorm.cpp).
		void startSkinSwitchStorm();
		// The toolbar and dock arrangement as the window stores it, and the
		// step that applies a stored one when the window opens.
		QByteArray windowState() const;
		void restoreWindowState(const QByteArray& state);
		// The analysis dock's height on opening, from a stored extra height
		// (an invalid QVariant for none), and the switch that lets the next
		// show of the window run that step again.
		void restoreAnalysisDockHeight(const QVariant& stored);
		void rearmAnalysisDockHeightRestore();
		// The phone shell's processing control (nullptr outside phone mode),
		// for the preview's state scenes.
		ProcessingControl* processingControl() const;
		// Expands or collapses the phone graph dock as a tap on its bar would.
		void setPhoneGraphExpanded(bool expanded);

	private:
		MainWindow& mainWindow;
	};
	Probe probe();

protected:
	void closeEvent(QCloseEvent* event) override;
	void showEvent(QShowEvent* event) override;
	// Custom window chrome: removes the native caption while keeping native
	// move/snap/resize (see MainWindowParts/MainWindow.Frame.cpp).
	bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
	// The custom frame's one-pixel outline (outlinesWindow) follows the
	// window's state and activation, and is painted here.
	void changeEvent(QEvent* event) override;
	void paintEvent(QPaintEvent* event) override;

private slots:
	void deviceSelected(int index);
	void channelConfigurationSelected(int index);
	void linesChanged();

	bool on_tabWidget_tabCloseRequested(int index);
	void on_actionOpen_triggered();
	void on_actionSave_triggered();
	void on_actionSaveAs_triggered();
	void on_actionNew_triggered();
	void recentFileSelected();

	void on_actionUndo_triggered();
	void on_actionRedo_triggered();
	void on_actionCut_triggered();
	void on_actionCopy_triggered();
	void on_actionPaste_triggered();
	void on_actionDelete_triggered();
	void on_actionSelectAll_triggered();

	void instantModeEnabled(bool enabled);
	void on_tabWidget_currentChanged(int index);
	void on_startFromComboBox_activated(int index);
	void on_analysisChannelComboBox_activated(int index);
	void on_resolutionSpinBox_valueChanged(int value);
	void updateAnalysisPanel();

	void on_mainToolBar_visibilityChanged(bool visible);
	void on_analysisDockWidget_visibilityChanged(bool visible);
	void on_actionToolbar_triggered(bool checked);
	void on_actionAnalysisPanel_triggered(bool checked);

#ifdef Q_OS_WIN
	void on_actionApoSettings_triggered();
#endif
	void on_actionOpenConfigFolder_triggered();
	void on_actionOpenProgramFolder_triggered();
#ifdef Q_OS_WIN
	void on_actionAutomaticUpdates_toggled(bool checked);
	void on_actionIgnoreConvolutionSilence_triggered(bool checked);
	void on_actionParallelConvolution_triggered(bool checked);
	void on_actionManageProcessorMinimum_triggered(bool checked);
	void on_actionEfficiencyCoreProcessing_triggered(bool checked);
	void on_actionReloadCrashedPlugins_triggered(bool checked);
	void on_actionRestartAudioService_triggered();
	void on_actionCheckForUpdates_triggered();
	void on_actionOpenBenchmark_triggered();
#endif
	void on_actionReportProblem_triggered();
	void languageSelected(bool selected);
	void interfaceModeSelected(QAction* action);
	void skinSelected(QAction* action);
	void darkThemeToggled(bool checked);
	void knobRangeSelected(QAction* action);
	void on_graphPositionComboBox_currentIndexChanged(int index);
	void nativeTitleBarToggled(bool checked);
	void toggleGraphFullscreen();
	void on_actionResetAllGlobalPreferences_triggered();
	void on_actionResetAllFileSpecificPreferences_triggered();

private:
#ifndef Q_OS_WIN
	void removeWindowsActions();
#endif
	void startSkinSwitchStorm();
	void applySkinAndRebuild();
	void selectInterface(FilterTable::RenderMode mode, const QString& selectedSkin);
	void persistSkinChoice();
	void syncInterfaceMenu();
	void executeStartAnalysis();
	// Writes one document and applies the widget-free transition for its save
	// reason. Callers do not repair title/path/dirty state themselves.
	DocumentSaveTransition saveDocument(OpenDocument& document, DocumentSaveReason reason,
		const QString& newPath = QString());
	FilterTable* addTab(QString title, QString tooltip, QString configPath, QList<QString> lines);
	void getDeviceAndChannelMask(std::shared_ptr<AbstractAPOInfo>* selectedDevice, int* channelMask);
	// The badge for apoInfo; an endpoint's format is probed off the UI thread
	// (DeviceFormatBadgeState::whileProbing says what shows meanwhile).
	void updateDeviceFormatBadge(const std::shared_ptr<AbstractAPOInfo>& apoInfo);
	void applyDeviceFormatBadge(const DeviceFormatBadgeState& badge);
	// The last of doChecks' warnings; it runs once the endpoint format scan
	// has reported.
	void checkAudioEnhancements();
	// Brings what the user has typed or turned but not yet committed into the
	// documents: the focused editor's text, and the state of embedded plug-in
	// panels. Every save and the close check run it first (#459).
	void commitPendingEdits();
	bool askForClose(int tabIndex);
	void loadPreferences();
	void savePreferences();
	void updateRecentFiles();
	void setupRedesignActions();
	void setupWindowChrome();
	// The phone shell (MainWindowParts/MainWindow.Phone.cpp, docs/PhoneLayout.md):
	// the app bar and banner in place of title bar, menu bar and toolbar, the
	// sheets that replace the menus and the tab bar, and the graph bar.
	void setupPhoneShell();
	void syncPhoneTitle();
	void dressPhoneScrollBars(class QScrollArea* area);
	void openPhoneMenuSheet();
	// The phone's open files are a stack over home, the configuration
	// folder's config.txt (docs/PhoneLayout.md, 'Home and modules'): opening
	// a file puts it on top, going up closes it.
	QString phoneHomePath() const;
	bool isPhoneHome(const OpenDocument& document) const;
	void phoneGoUp();
	void phoneReturnTo(int tabIndex);
	void openPhoneSkinSheet();
	void openPhoneKnobRangeSheet();
	void openPhoneLanguageSheet();
	// The app updating itself (phone/AppUpdates.h): the menu button's dot
	// while an update waits, and the sheet that checks, downloads and
	// installs.
	void syncPhoneUpdateBadge();
	void openPhoneUpdateSheet();
	// The phone's file sheets: the configuration folder's *.txt files,
	// newest first, without navigation or paths.
	QFileInfoList phoneConfigFiles() const;
	void openPhoneFileSheet();
	// The path to save to, or empty when the sheet was dismissed.
	QString askPhoneSavePath(const QString& currentName);
	void setupPhoneGraphDock();
	void applyPhoneGraphDock();
	void applyRedesignPreferences();
	QByteArray currentWindowState() const;
	void applyWindowState(const QByteArray& state);
	// How far above its floor the analysis dock stands: the height the user
	// dragged on top of what the contents need. Read before a change to the
	// contents and handed to updateAnalysisDockFloor after it.
	int analysisDockExtra() const;
	void updateAnalysisDockFloor(int extra);
	// Gives the analysis dock the extra height the user last chose, from the
	// stored value (EditorSettings::analysisDockExtraHeight). Runs once, after
	// the window is first shown and the docks have their sizes.
	void restoreAnalysisDockHeight(const QVariant& stored);
	// Whether the controls sit beside the graph (dock above or below the list)
	// rather than over it (dock on the right).
	bool analysisControlsBesideGraph() const;
	// Re-tint the toolbar and menu action icons from the active skin's
	// tokens; wired to SkinManager::skinChanged in the constructor so every
	// switch path (menu, shortcut, preferences) re-dresses the chrome.
	void dressSkinChrome();
	void syncKnobRangeActions();
	void setCurrentRenderMode(FilterTable::RenderMode mode);
	// Polls the process-owned UpdateSession for a staged background update and raises the
	// bottom toast once when one appears (the download itself stays silent).
	void watchForPendingUpdate();
	QString downloadedUpdateMessage() const;
	void restartWindowsAudio();
#ifdef Q_OS_WIN
	// An ASIO entry's rate and channel count are those of its last stream
	// (asio/StreamFacts.h). Reads them again when a stream is recorded.
	void watchAsioStreams();
	void refreshAsioDevices();
	// The convolution engine options in the Settings menu: the check marks show
	// what the registry holds, and a change is one elevated run of this exe.
	void refreshEngineOptions();
	// The number of EQ ASIO Loopback channels (#662): one value for the user,
	// read by the ASIO wrapper when an application opens an entry.
	void setupAsioLoopbackChannels();
	void refreshAsioLoopbackChannels();
	void setupAsioBuffer();
	void refreshAsioBuffer();
	void changeEngineOption(QAction* action, engineoptions::Option option, bool enabled);
#endif
	void showManualCheckNotice(ManualCheckNotice notice);
	FilterTable* filterTableForTab(int tabIndex) const;
	FilterTable* currentFilterTable() const;
	void forEachFilterTable(const std::function<void(int, FilterTable*)>& visitor) const;
	// The document of a tab, or of the tab showing table; nullptr when there
	// is none.
	OpenDocument* documentForTab(int tabIndex) const;
	OpenDocument* documentForTable(const FilterTable* table) const;
	// Writes the document's title (with its unsaved-changes '*') and path
	// into its tab.
	void showDocumentTitle(const OpenDocument& document);
	// A row imported files into the config directory: a tab showing one of
	// the originals now shows its copy (DocumentPaths::followImport), with
	// its rows rebuilt so relative references resolve from the copy's folder.
	void followImportedFiles(const QVector<EqAPO::Import::PlacedFile>& placed);
	void updateDirtyStatus();
	// Runs an instant-mode save that is still waiting out its debounce, so
	// closing a tab or the window inside that window does not drop the last
	// edit. A failed save marks the tab unsaved.
	void flushPendingInstantSave(int tabIndex);
	// Grey the Edit-menu undo/redo entries out while the active tab's history
	// has nothing to step to; without this they always render enabled and
	// silently no-op, which reads as "undo/redo is gone".
	void updateUndoRedoActions();
	// The undo was always in the toolbar and on Ctrl+Z, but nothing said so
	// at the moment it matters, right after a filter was removed by mistake
	// (#456). Shows removalNotice with an Undo button for that table.
	void announceRemoval(FilterTable* filterTable, int count);
	void dismissRemovalNotice();
	template<class T> QList<T> toQList(const std::vector<T>& vector);

	std::unique_ptr<Ui::MainWindow> ui;

	QDir configDir;
	QCheckBox* instantModeCheckBox;
	QLabel* dirtyStatusLabel = nullptr;
	QComboBox* deviceComboBox;
	QLabel* deviceFormatBadge = nullptr;
	QComboBox* channelConfigurationComboBox;
	QList<std::shared_ptr<AbstractAPOInfo>> outputDevices;
	QList<std::shared_ptr<AbstractAPOInfo>> inputDevices;
	std::shared_ptr<AbstractAPOInfo> defaultOutputDevice;
	// One per open tab, found through the tab's page (tabs can be moved):
	// what the tab shows and its instant-mode save debounce (audit #422 D5).
	std::vector<std::unique_ptr<OpenDocument>> documents;
	// Counts badge requests, so a probe result for an earlier selection is
	// dropped.
	unsigned deviceFormatGeneration = 0;
	// The endpoint whose probed format the badge shows; empty when it shows
	// none (no device, an ASIO interface, or the empty state).
	QString deviceFormatEndpoint;
	EqGraphView* eqGraphView = nullptr;
	std::unique_ptr<AnalysisThread> analysisThread;
	QTimer* analysisDebounceTimer = nullptr;
	Probe::State probeState;
	// Forwarding aliases keep the separately maintained MainWindowParts callers
	// source-compatible; the storage belongs to Probe (audit #467 TD-75).
	std::function<void()>& analysisProbeSaveStarted = probeState.saveStarted;
	std::function<void()>& analysisProbeParametersSet = probeState.parametersSet;
	std::function<void(double, double, double)>& analysisProbePanelUpdated = probeState.panelUpdated;
	bool restart = false;
	bool noSavePreferences = false;
	bool noSaveFilePreferences = false;
	bool& skinPersistenceSuppressed = probeState.skinPersistenceSuppressed;
	QStringList recentFiles;
	QString skinId = QStringLiteral("studio");
	bool skinDark = true;
	bool graphFullscreen = false;
	bool analysisDockHeightRestored = false;
	// The dock's least height as updateAnalysisDockFloor last set it; 0 before.
	int analysisDockFloorHeight = 0;
	// The dock's extra height when the graph went fullscreen, given back when
	// it leaves.
	int analysisDockExtraBeforeFullscreen = 0;
	// Snapshot for leaving graph fullscreen: hiding the toolbar on the way in
	// unchecks actionToolbar through the visibilityChanged sync, so the
	// action's checked state cannot say whether the user wanted the bar.
	bool toolbarVisibleBeforeGraphFullscreen = true;
	// 0 = top, 1 = bottom (default, matching the original Equalizer APO), 2 = right.
	int graphDockPosition = 1;
	FilterTable::RenderMode currentRenderMode = FilterTable::ModernCards;
	QActionGroup* interfaceModeActionGroup = nullptr;
	QMenu* modernCardsMenu = nullptr;
	QMenu* modernRowsMenu = nullptr;
	QList<QAction*> skinShortcutActions;
	QAction* darkThemeAction = nullptr;
	QAction* fullscreenGraphAction = nullptr;
	QActionGroup* knobRangeActionGroup = nullptr;
	QActionGroup* asioLoopbackChannelsGroup = nullptr;
	QActionGroup* asioBufferGroup = nullptr;
	// Custom window chrome (frameless caption); nullptr when the
	// interface/nativeTitleBar escape hatch keeps the stock caption.
	TitleBar* titleBar = nullptr;
	bool useCustomFrame = true;
	// Whether the window draws a one-pixel outline around itself: on Windows
	// 10 with the custom frame, while it is neither maximized nor full screen.
	// Windows 10 draws no border once the caption is gone, so a light skin ran
	// straight into a light window behind it (File Explorer, for one).
	bool outlinesWindow() const;
	// Insets the contents by the outline's pixel (or gives it back) and
	// repaints the outline; run after anything outlinesWindow reads changes.
	void updateWindowOutline();
	// The phone shell's parts; all nullptr outside phone mode.
	PhoneAppBar* phoneAppBar = nullptr;
	ProcessingBanner* phoneBanner = nullptr;
	ProcessingControl* phoneProcessing = nullptr;
	PhoneGraphBar* phoneGraphBar = nullptr;
	bool phoneGraphExpanded = false;
	// Hands caption and edge hit tests from native child windows back to
	// the frame (WindowFrameHitTest::forwardFromChild).
#ifdef Q_OS_WIN
	std::unique_ptr<WindowFrameHitTest::ChildHitForwarder> frameChildForwarder;
	// A second start's WM_COPYDATA (SingleInstance::sendArguments): brings
	// the window forward and opens the files it names. False for any other
	// message.
	bool takeForwardedLaunch(void* message, qintptr* result);
	// The handle acceptForwardedLaunches marked; the mark comes off before
	// the window is destroyed.
	WId forwardedLaunchWindow = 0;
#endif
	// Bottom-centre notice for the staged auto-update (created on demand).
	UpdateToast* updateToast = nullptr;
	// Bottom-centre notice that the last analysis found a line whose filter could
	// not be set up, so the configuration was not applied (created on demand).
	UpdateToast* loadNotice = nullptr;
	// Bottom-centre notice after a removal, carrying the undo (created on
	// demand). Any later edit, undo, redo or tab switch takes it down.
	UpdateToast* removalNotice = nullptr;
	QTimer* updateNoticeTimer = nullptr;
	QTimer* manualUpdateTimer = nullptr;
	bool engineRestartOffered = false;
	UpdateSession* updateSession = nullptr;
	bool analysisLayoutTestMode = false;
};

Q_DECLARE_METATYPE(std::shared_ptr<AbstractAPOInfo>)
