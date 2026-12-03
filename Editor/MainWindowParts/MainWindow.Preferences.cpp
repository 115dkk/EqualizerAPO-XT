/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer forked from Equalizer APO.
	Copyright (C) 2014 Jonas Thedering (Equalizer APO)
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/helpers/EditorSettingsStore.h"
#include <sstream>
#include "services/registry/RegistryPaths.h"
#include <QDockWidget>
#include <QDrag>
#include <QElapsedTimer>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStringBuilder>
#include <QScrollArea>
#include <QSizePolicy>
#include <QFileInfo>
#include <QFileDialog>
#include <QMessageBox>
#include <QMenu>
#include <QProcess>
#include <QKeySequence>
#include <QSettings>
#include <QSignalBlocker>

#define WIN32_LEAN_AND_MEAN
#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

#include "services/logging/Logging.h"
#include "audio/ChannelLayout.h"
#include "Editor/helpers/GUIChannelHelper.h"
#include "Editor/helpers/GUIHelper.h"
#include "services/settings/EditorSettings.h"
#include "version.h"
#ifdef Q_OS_WIN
#include "Editor/import/LegacyMigration.h"
#endif
#include "Editor/phone/PhoneLayout.h"
#include "Editor/widgets/TitleBar.h"
#include "FilterTable.h"
#include "MainWindow.h"
#include "Editor/EditorGates.h"
#include "Editor/MainWindowParts/OpenDocument.h"
#include "SkinManager.h"
#include "skins/SkinThemeData.h"
#include "ui_MainWindow.h"
#include "devices/AbstractAPOInfo.h"
#include <memory>

using std::find;
using std::list;
using std::set;
using std::shared_ptr;
using std::string;
using std::stringstream;
using std::vector;
using std::wstring;


namespace
{
// Version tag for QMainWindow::saveState()/restoreState(). restoreState() applies
// a saved dock/toolbar/menu layout onto the live QMainWindowLayout by matching
// object names; feeding it a state whose structure no longer matches the running
// build can dereference a missing layout item and crash inside QMainWindowLayout
// during the first show(). Passing a version makes restoreState() reject any
// state that was not written with the same number (it returns false and applies
// nothing, so the window just falls back to the default layout once). BUMP THIS
// whenever the QMainWindow's toolbars/dock widgets/menu-widget structure changes,
// so stale layouts from older builds are discarded instead of force-applied.
const int kWindowStateVersion = 1;

FilterTable::RenderMode renderModeForListMode(EditorSettings::ListMode mode)
{
	switch (mode)
	{
	case EditorSettings::ListMode::Cards:
		return FilterTable::ModernCards;
	case EditorSettings::ListMode::Rows:
		return FilterTable::ModernRows;
	case EditorSettings::ListMode::LegacyEditor:
		return FilterTable::LegacyEditor;
	}
	return FilterTable::ModernCards;
}

EditorSettings::ListMode listModeForRenderMode(FilterTable::RenderMode mode)
{
	switch (mode)
	{
	case FilterTable::ModernCards:
		return EditorSettings::ListMode::Cards;
	case FilterTable::ModernRows:
		return EditorSettings::ListMode::Rows;
	case FilterTable::LegacyEditor:
		return EditorSettings::ListMode::LegacyEditor;
	}
	return EditorSettings::ListMode::Cards;
}
}

void MainWindow::loadPreferences()
{
#ifdef Q_OS_WIN
	const auto headlessMode = EditorGates::headlessListMode();
#else
	const std::optional<EditorSettings::ListMode> headlessMode;
#endif
	// A headless window has its own configuration folder. Even the preference
	// migrations must use a throwaway store, never the user's registry.
	QSettings settings = EditorSettingsStore::openStore();
#ifdef Q_OS_WIN
	{
		const QSignalBlocker blocker(ui->actionAutomaticUpdates);
		ui->actionAutomaticUpdates->setChecked(EditorSettings::readAutomaticUpdates(settings));
	}
#endif

	// Keep the live-window gates' existing skin choice, but only read it. The
	// mode and any migration writes above belong to the throwaway settings.
	const QSettings savedSettings(EditorSettingsStore::path(EDITOR_REGPATH), QSettings::NativeFormat);
	const EditorSettings::SkinChoice choice = EditorSettings::readSkinChoice(savedSettings, GUIHelper::isSystemDarkMode());
	skinId = choice.id;
	skinDark = choice.dark;
#ifdef Q_OS_WIN
	if (headlessMode.has_value())
	{
		// A check that names its window's skin does not depend on what this
		// machine has saved. A runner has nothing saved and opens the default
		// skin, so a check of rows would run in cards there unless it says
		// which skin it means.
		if (const auto windowSkin = EditorGates::headlessWindowSkin(); windowSkin.has_value())
		{
			skinId = *windowSkin;
			skinDark = false;
		}
	}
#endif
	currentRenderMode = renderModeForListMode(headlessMode.has_value() ? *headlessMode : EditorSettings::readListMode(settings));
#ifdef Q_OS_WIN
	if (headlessMode.has_value())
		EditorGates::noteListModeSkin(skinId);
#endif
	// The layout probe starts from a clean, deterministic right dock without
	// reading or mutating the user's saved window arrangement.
	graphDockPosition = analysisLayoutTestMode ? 2
		: qBound(0, settings.value(QLatin1String(EditorSettings::Keys::GraphDockPosition), 1).toInt(), 2);
	applyRedesignPreferences();

	QVariant geometryValue = analysisLayoutTestMode ? QVariant() : settings.value(QLatin1String(EditorSettings::Keys::Geometry));
	if (geometryValue.isValid())
		restoreGeometry(geometryValue.toByteArray());
	instantModeCheckBox->setChecked(settings.value(QLatin1String(EditorSettings::Keys::InstantMode), true).toBool());
	QList<EditorSettings::DeviceChoice> deviceChoices;
	for (int i = 0; i < deviceComboBox->count(); i++)
	{
		shared_ptr<AbstractAPOInfo> apoInfo = deviceComboBox->itemData(i).value<shared_ptr<AbstractAPOInfo>>();
		deviceChoices.append(apoInfo != nullptr ? EditorSettings::DeviceChoice{
			QString::fromStdWString(apoInfo->getDeviceGuid()),
			QString::fromStdWString(apoInfo->getDeviceString()), apoInfo->isInput() } : EditorSettings::DeviceChoice{});
	}
	const int selectedDeviceIndex = EditorSettings::readSelectedDevice(settings, deviceChoices);
	if (selectedDeviceIndex >= 0)
		deviceComboBox->setCurrentIndex(selectedDeviceIndex);
	deviceSelected(deviceComboBox->currentIndex());

	int selectedChannelMask = settings.value(QLatin1String(EditorSettings::Keys::SelectedChannelMask)).toInt();
	if (selectedChannelMask != 0)
	{
		int index = channelConfigurationComboBox->findData(selectedChannelMask);
		if (index != -1)
			channelConfigurationComboBox->setCurrentIndex(index);
	}
	channelConfigurationSelected(channelConfigurationComboBox->currentIndex());

	ui->startFromComboBox->setCurrentIndex(settings.value(QLatin1String(EditorSettings::Keys::AnalysisStartFrom)).toInt());
	ui->analysisChannelComboBox->setCurrentText(settings.value(QLatin1String(EditorSettings::Keys::AnalysisChannel)).toString());
	ui->resolutionSpinBox->setValue(settings.value(QLatin1String(EditorSettings::Keys::AnalysisResolution), 65536).toInt());

	QVariant openFilesValue = analysisLayoutTestMode ? QVariant() : settings.value(QLatin1String(EditorSettings::Keys::OpenFiles));
	int tabIndex = settings.value(QLatin1String(EditorSettings::Keys::TabIndex)).toInt();
	if (openFilesValue.isValid())
	{
		QStringList fileList = openFilesValue.toStringList();
		// A phone's open files are a stack over home, with the top one shown.
		if (PhoneLayout::active())
		{
			fileList = DocumentPaths::stackOverHome(fileList, phoneHomePath(), QFileInfo::exists(phoneHomePath()));
			tabIndex = static_cast<int>(fileList.size()) - 1;
		}
		for (int i = 0; i < fileList.size(); i++)
		{
			// Saved absolute paths may predate a config migration; a tab
			// restored into the legacy folder would edit files the audio
			// pipeline no longer reads.
#ifdef Q_OS_WIN
			load(EqAPO::Import::LegacyMigration::adoptMigratedFile(fileList[i]));
#else
			load(fileList[i]);
#endif
			if (i == tabIndex)
				tabIndex = ui->tabWidget->currentIndex();
		}
	}
	ui->tabWidget->setCurrentIndex(tabIndex);
	recentFiles = settings.value(QLatin1String(EditorSettings::Keys::RecentFiles)).toStringList();
#ifdef Q_OS_WIN
	for (QString& recentFile : recentFiles)
		recentFile = EqAPO::Import::LegacyMigration::adoptMigratedFile(recentFile);
#endif
	recentFiles.removeDuplicates();
	updateRecentFiles();

	QVariant languageValue = settings.value(QLatin1String(EditorSettings::Keys::Language));
	QLocale::Language language;
	if (languageValue.isValid())
		language = QLocale(languageValue.toString()).language();
	else
		language = QLocale::AnyLanguage;

	for (QAction* action : ui->menuLanguage->actions())
		action->setChecked(action->data().toInt() == language);

	// load window state after initializing channels as it may trigger on_analysisDockWidget_visibilityChanged when analysis panel is detached
	QVariant stateValue = analysisLayoutTestMode ? QVariant() : settings.value(QLatin1String(EditorSettings::Keys::WindowState));
	if (stateValue.isValid())
		applyWindowState(stateValue.toByteArray());
	// The saved window state can carry a hidden main toolbar (e.g. the app
	// was closed while the graph was fullscreen, which hides it), and nothing
	// else ever re-shows it - the "the save/tools row is gone" report, with
	// no obvious way back for the user. Toolbar visibility is session
	// chrome, not a persisted preference: every session starts with it on.
	ui->mainToolBar->setVisible(!PhoneLayout::active());
	applyRedesignPreferences();
	updateUndoRedoActions();
}

#ifdef Q_OS_WIN
void MainWindow::on_actionAutomaticUpdates_toggled(bool checked)
{
	QSettings settings = EditorSettingsStore::openStore();
	EditorSettings::writeAutomaticUpdates(settings, checked);
}

#endif

void MainWindow::savePreferences()
{
	if (noSavePreferences)
		return;

	QSettings settings = EditorSettingsStore::openStore();
	settings.setValue(QLatin1String(EditorSettings::Keys::Geometry), saveGeometry());
	settings.setValue(QLatin1String(EditorSettings::Keys::WindowState), currentWindowState());
	settings.setValue(QLatin1String(EditorSettings::Keys::InstantMode), instantModeCheckBox->isChecked());
	shared_ptr<AbstractAPOInfo> selectedDevice = deviceComboBox->currentData().value<shared_ptr<AbstractAPOInfo>>();
	EditorSettings::writeSelectedDevice(settings, selectedDevice != nullptr ? EditorSettings::DeviceChoice{
		QString::fromStdWString(selectedDevice->getDeviceGuid()),
		QString::fromStdWString(selectedDevice->getDeviceString()), selectedDevice->isInput() } : EditorSettings::DeviceChoice{});
	int channelMask = channelConfigurationComboBox->currentData().toInt();
	settings.setValue(QLatin1String(EditorSettings::Keys::SelectedChannelMask), channelMask);

	settings.setValue(QLatin1String(EditorSettings::Keys::AnalysisStartFrom), ui->startFromComboBox->currentIndex());
	settings.setValue(QLatin1String(EditorSettings::Keys::AnalysisChannel), ui->analysisChannelComboBox->currentText());
	settings.setValue(QLatin1String(EditorSettings::Keys::AnalysisResolution), ui->resolutionSpinBox->value());
	// Only where the height is the user's: not while the graph fills the
	// window, and not on the right, where the dock is as tall as the window.
	if (isVisible() && !graphFullscreen && !ui->analysisDockWidget->isHidden() && analysisControlsBesideGraph()
		&& !PhoneLayout::active())
		settings.setValue(QLatin1String(EditorSettings::Keys::AnalysisDockExtraHeight), analysisDockExtra());
	// analysis/zoomX/zoomY are intentionally not persisted: the active graph
	// (EqGraphView) does not expose zoom, and persisting the hidden legacy
	// view's zoom would only resurrect the bug where reloads applied stale
	// zoom to the legacy scene.

	QStringList fileList;
	forEachFilterTable([&](int, FilterTable* filterTable) {
		if (filterTable->getConfigPath().length() > 0)
			fileList.append(filterTable->getConfigPath());
	});
	settings.setValue(QLatin1String(EditorSettings::Keys::OpenFiles), fileList);
	settings.setValue(QLatin1String(EditorSettings::Keys::TabIndex), ui->tabWidget->currentIndex());
	settings.setValue(QLatin1String(EditorSettings::Keys::RecentFiles), recentFiles);
	if (!skinPersistenceSuppressed)
	{
		EditorSettings::writeSkinChoice(settings, { skinId, skinDark });
		EditorSettings::writeListMode(settings, listModeForRenderMode(currentRenderMode));
	}
	settings.setValue(QLatin1String(EditorSettings::Keys::GraphDockPosition), graphDockPosition);

	settings.sync();
}

void MainWindow::updateRecentFiles()
{
	QList<QAction*> actions = ui->menuFile->actions();
	int separatorsFound = 0;
	for (int i = actions.size() - 1; i >= 0; i--)
	{
		QAction* action = actions[i];
		if (action->isSeparator())
		{
			separatorsFound++;

			if (separatorsFound == 1)
			{
				QList<QAction*> newActions;
				for (const QString& recentFile : recentFiles)
				{
					QAction* newAction = new QAction(recentFile, ui->menuFile);
					connect(newAction, SIGNAL(triggered(bool)), this, SLOT(recentFileSelected()));
					newActions.append(newAction);
				}
				ui->menuFile->insertActions(action, newActions);
			}
			else
			{
				break;
			}
		}
		else if (separatorsFound >= 1)
		{
			ui->menuFile->removeAction(action);
		}
	}
}

QString MainWindow::interfaceSkinName(const QString& id)
{
	// Which skins exist and in what order comes from SkinThemeData::roster(); this
	// only supplies the translated names. A roster id with no name here shows as
	// its raw id - visible and reportable, unlike the old hand-written list, where
	// a forgotten skin was simply absent from the menu.
	const QHash<QString, QString> skinNames = {
		{ QStringLiteral("studio"), tr("Studio Glass") },
		{ QStringLiteral("minimal"), tr("Precision Minimal") },
		{ QStringLiteral("flat"), tr("Stock Flat") },
		{ QStringLiteral("rack"), tr("Hardware Rack") },
		{ QStringLiteral("matrix"), tr("Signal Matrix") }
	};
	return skinNames.value(id, id);
}

void MainWindow::setupRedesignActions()
{
	QMenu* interfaceMenu = ui->menuView->addMenu(tr("Interface"));

	interfaceModeActionGroup = new QActionGroup(this);
	interfaceModeActionGroup->setExclusive(true);
	modernCardsMenu = interfaceMenu->addMenu(tr("Modern cards"));
	modernRowsMenu = interfaceMenu->addMenu(tr("Modern rows"));
	for (QMenu* menu : { modernCardsMenu, modernRowsMenu })
	{
		// These summarize a presentation, not a second exclusive choice. Opening
		// a submenu must never change the selected presentation.
		menu->menuAction()->setCheckable(true);
		connect(menu->menuAction(), &QAction::triggered, this, &MainWindow::syncInterfaceMenu);
		connect(menu, &QMenu::aboutToShow, this, &MainWindow::syncInterfaceMenu);
	}
	connect(interfaceMenu, &QMenu::aboutToShow, this, &MainWindow::syncInterfaceMenu);
	for (const QString& id : SkinThemeData::ids())
	{
		for (FilterTable::RenderMode mode : { FilterTable::ModernCards, FilterTable::ModernRows })
		{
			if (mode == FilterTable::ModernRows && !SkinManager::instance()->skinSupportsRows(id))
				continue;
			QMenu* menu = mode == FilterTable::ModernCards ? modernCardsMenu : modernRowsMenu;
			QAction* action = menu->addAction(interfaceSkinName(id));
			action->setCheckable(true);
			action->setData(QVariantMap{
				{ QStringLiteral("mode"), static_cast<int>(mode) }, { QStringLiteral("skin"), id }
			});
			interfaceModeActionGroup->addAction(action);
		}
		// Only these window actions own the key sequences. Menu text may show
		// them after a tab without registering an ambiguous second shortcut.
		QAction* shortcut = new QAction(this);
		shortcut->setObjectName(QStringLiteral("SkinShortcut_%1").arg(id));
		shortcut->setData(id);
		shortcut->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+%1").arg(skinShortcutActions.size() + 1)));
		shortcut->setShortcutContext(Qt::WindowShortcut);
		addAction(shortcut);
		skinShortcutActions.append(shortcut);
		connect(shortcut, &QAction::triggered, this, [this, shortcut]() { skinSelected(shortcut); });
	}
	QAction* legacyAction = interfaceMenu->addAction(tr("Legacy editor"));
	legacyAction->setCheckable(true);
	legacyAction->setData(QVariantMap{ { QStringLiteral("mode"), static_cast<int>(FilterTable::LegacyEditor) } });
	interfaceModeActionGroup->addAction(legacyAction);
	connect(interfaceModeActionGroup, SIGNAL(triggered(QAction*)), this, SLOT(interfaceModeSelected(QAction*)));

	interfaceMenu->addSeparator();
	darkThemeAction = interfaceMenu->addAction(tr("Dark theme"));
	darkThemeAction->setCheckable(true);
	darkThemeAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+D")));
	connect(darkThemeAction, SIGNAL(toggled(bool)), this, SLOT(darkThemeToggled(bool)));

	// Heritage is unskinned, but both submenus remain available to restart
	// into a modern presentation.
	syncInterfaceMenu();

	interfaceMenu->addSeparator();

	// The gain knobs (Preamp card, biquad gain dial) span a configurable ±range;
	// typed values keep the full command range. Data: the range in dB, 0.0 marks
	// the "Custom..." entry which asks for a number.
	QMenu* knobRangeMenu = interfaceMenu->addMenu(tr("Knob gain range"));
	knobRangeActionGroup = new QActionGroup(this);
	knobRangeActionGroup->setExclusive(true);
	for (double range : { 6.0, 12.0, 20.0, 40.0, 100.0 })
	{
		QAction* action = knobRangeMenu->addAction(tr("±%1 dB").arg(range));
		action->setCheckable(true);
		action->setData(range);
		knobRangeActionGroup->addAction(action);
	}
	QAction* customRangeAction = knobRangeMenu->addAction(tr("Custom..."));
	customRangeAction->setCheckable(true);
	customRangeAction->setData(0.0);
	knobRangeActionGroup->addAction(customRangeAction);
	connect(knobRangeActionGroup, SIGNAL(triggered(QAction*)), this, SLOT(knobRangeSelected(QAction*)));

	// The graph position is chosen explicitly via the dropdown in the analysis
	// panel's control bar (graphPositionComboBox), so no position action here.
	// Checkable so the menu shows whether the mode is on; the slot keeps the
	// check in step when the shortcut toggles it.
	fullscreenGraphAction = interfaceMenu->addAction(tr("Fullscreen graph"));
	fullscreenGraphAction->setCheckable(true);
	fullscreenGraphAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+F")));
	connect(fullscreenGraphAction, SIGNAL(triggered()), this, SLOT(toggleGraphFullscreen()));

	// Escape hatch for the custom window chrome: machines where the
	// frameless caption misbehaves can restore the stock Windows title bar
	// (takes effect after a restart, mirroring the language flow).
	interfaceMenu->addSeparator();
	QAction* nativeTitleAction = interfaceMenu->addAction(tr("Native title bar"));
	nativeTitleAction->setCheckable(true);
	nativeTitleAction->setChecked(!useCustomFrame);
	connect(nativeTitleAction, SIGNAL(toggled(bool)), this, SLOT(nativeTitleBarToggled(bool)));

	// The Windows file dialog instead of the skinned one, for users who
	// want Explorer's own view there (issue #508). Read each time a dialog
	// opens, so no restart.
	QAction* nativeFileDialogAction = interfaceMenu->addAction(tr("Windows file dialog"));
	nativeFileDialogAction->setCheckable(true);
	nativeFileDialogAction->setChecked(GUIHelper::useNativeFileDialog());
	connect(nativeFileDialogAction, &QAction::toggled, this,
		[](bool checked) { GUIHelper::setUseNativeFileDialog(checked); });
}

void MainWindow::syncInterfaceMenu()
{
	if (interfaceModeActionGroup == nullptr)
		return;
	for (QAction* action : interfaceModeActionGroup->actions())
	{
		const QVariantMap choice = action->data().toMap();
		const auto mode = static_cast<FilterTable::RenderMode>(choice.value(QStringLiteral("mode")).toInt());
		const QString id = choice.value(QStringLiteral("skin")).toString();
		action->setChecked(mode == currentRenderMode && (mode == FilterTable::LegacyEditor || id == skinId));
		if (mode != FilterTable::LegacyEditor)
		{
			QString text = action->text().section(QLatin1Char('\t'), 0, 0);
			if (mode == currentRenderMode)
				for (const QAction* shortcut : skinShortcutActions)
					if (shortcut->data().toString() == id)
						text += QLatin1Char('\t') + shortcut->shortcut().toString(QKeySequence::NativeText);
			action->setText(text);
		}
	}
	for (QMenu* menu : { modernCardsMenu, modernRowsMenu })
	{
		if (menu == nullptr)
			continue;
		const QSignalBlocker blocker(menu->menuAction());
		menu->menuAction()->setChecked(currentRenderMode ==
			(menu == modernCardsMenu ? FilterTable::ModernCards : FilterTable::ModernRows));
	}
	if (darkThemeAction != nullptr)
		darkThemeAction->setEnabled(currentRenderMode != FilterTable::LegacyEditor);
}

// The companion DeviceSelector dresses itself from interface/skin +
// interface/dark at startup. Persist the presentation alongside that pair
// immediately, so both tools and a restarted Editor see the chosen state.
void MainWindow::persistSkinChoice()
{
	if (skinPersistenceSuppressed)
		return;
	QSettings settings = EditorSettingsStore::openStore();
	EditorSettings::writeSkinChoice(settings, { skinId, skinDark });
	EditorSettings::writeListMode(settings, listModeForRenderMode(currentRenderMode));
}

void MainWindow::syncKnobRangeActions()
{
	if (knobRangeActionGroup == nullptr)
		return;

	const double knobRange = GUIHelper::knobGainRange();
	QAction* customAction = nullptr;
	bool presetMatched = false;
	for (QAction* action : knobRangeActionGroup->actions())
	{
		const double value = action->data().toDouble();
		if (value == 0.0)
		{
			customAction = action;
			continue;
		}
		const bool matches = value == knobRange;
		action->setChecked(matches);
		presetMatched = presetMatched || matches;
	}
	if (customAction != nullptr)
	{
		customAction->setChecked(!presetMatched);
		customAction->setText(presetMatched
			? tr("Custom...")
			: tr("Custom (±%1 dB)...").arg(knobRange));
	}
}

void MainWindow::dressSkinChrome()
{
	// The toolbar is dressed by the active skin (icons + chrome); re-run on
	// every skin/dark switch so the tinted icons follow the new ink. The
	// menu-only actions (Save As + the Edit menu set) get the matching
	// neutral stroke icons here - they are not on the toolbar, so the skin
	// hook never sees them. (The custom title bar re-tints itself; it listens
	// to the same signal.)
	SkinManager::instance()->styleMainToolbar(ui->mainToolBar);
	const QColor menuInk(SkinManager::instance()->tokens().text);
	ui->actionSaveAs->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/save-as.svg"), menuInk, 18));
	ui->actionCut->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/cut.svg"), menuInk, 18));
	ui->actionCopy->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/copy.svg"), menuInk, 18));
	ui->actionPaste->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/paste.svg"), menuInk, 18));
	ui->actionDelete->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/trash.svg"), menuInk, 18));
	ui->actionSelectAll->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/select-all.svg"), menuInk, 18));
}

void MainWindow::applyRedesignPreferences()
{
	// Heritage is a whole presentation, not a skin: re-applying a skin here
	// would stomp applyHeritage's empty stylesheet and native palette with
	// the registry's last skin, mixing modern chrome around legacy rows.
	// Keeping skinId untouched also keeps the saved interface/skin from
	// being clobbered by a heritage session.
	if (!SkinManager::instance()->isHeritage())
	{
		SkinManager::instance()->applySkin(skinId, skinDark);
		skinId = SkinManager::instance()->currentSkinId();
		// The toolbar/menu dressing must not depend on applySkin actually
		// running: a same-skin re-apply emits no skinChanged (see
		// ISkin::styleMainToolbar's contract), which used to leave the
		// toolbar on the .ui's legacy .ico icons and without the skin's
		// chrome in every session that never switched skins - the "default
		// icons appear sometimes" report. dressSkinChrome is idempotent and
		// cheap, so run it directly.
		dressSkinChrome();
	}

	syncInterfaceMenu();
	if (darkThemeAction != nullptr)
	{
		darkThemeAction->blockSignals(true);
		darkThemeAction->setChecked(skinDark);
		darkThemeAction->blockSignals(false);
	}
	syncKnobRangeActions();

	ui->graphPositionComboBox->blockSignals(true);
	ui->graphPositionComboBox->setCurrentIndex(graphDockPosition);
	ui->graphPositionComboBox->blockSignals(false);

	ui->analysisDockWidget->setWindowTitle(tr("Graph"));
	bool graphWasShown = !ui->analysisDockWidget->isHidden();
	Qt::DockWidgetArea area = Qt::TopDockWidgetArea;
	if (graphDockPosition == 1)
		area = Qt::BottomDockWidgetArea;
	else if (graphDockPosition == 2)
		area = Qt::RightDockWidgetArea;
	// A phone keeps the graph at the bottom edge whatever the stored choice.
	if (PhoneLayout::active())
		area = Qt::BottomDockWidgetArea;
	const bool dockAreaChanged = dockWidgetArea(ui->analysisDockWidget) != area;
	// Read before the dock moves: an extra height dragged in one area says
	// nothing about another, and a dock that changes area starts at its floor.
	const int dockExtra = dockAreaChanged ? 0 : analysisDockExtra();
	// Re-home the analysis dock only when it is not already in the target area.
	// loadPreferences() runs this both before and after QMainWindow::restoreState();
	// removing and re-adding a dock that restoreState has just laid out can free a
	// QLayoutItem that the dock-area layout still references, and the first show()
	// then dereferences the dangling item (use-after-free crash on heavy/stale saved
	// layouts). Skipping the churn when the dock is already placed avoids creating
	// that dangling item without changing where the dock ends up; a genuine position
	// change (the graph-position dropdown) still re-homes because the current area
	// differs from the target.
	if (dockAreaChanged)
	{
		removeDockWidget(ui->analysisDockWidget);
		addDockWidget(area, ui->analysisDockWidget);
	}
	// The analysis controls live in a compact settings cell beside the graph
	// instead of a full-width strip above it. A top/bottom dock lays the cell
	// to the left of the graph; the narrow right dock stacks it above the
	// graph instead.
	const bool dockOnRight = area == Qt::RightDockWidgetArea;
	ui->analysisDockLayout->setDirection(dockOnRight
		? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);

	// Beside a top/bottom graph this is intentionally a compact settings cell
	// (analysisControlBarWidth). Above a right-side graph that cap made the controls look like a
	// clipped header stranded on the left. Let the same form fill the dock in
	// that orientation, while preserving the compact horizontal layout.
	QSizePolicy controlPolicy = ui->analysisControlBar->sizePolicy();
	controlPolicy.setHorizontalPolicy(dockOnRight ? QSizePolicy::Expanding : QSizePolicy::Maximum);
	// The column is as tall as its rows and keeps to the top of the dock.
	// Beside a graph the user dragged taller it does not stretch its frame
	// over rows it does not have.
	controlPolicy.setVerticalPolicy(QSizePolicy::Fixed);
	ui->analysisControlBar->setSizePolicy(controlPolicy);
	ui->analysisDockLayout->setAlignment(ui->analysisControlBar, dockOnRight ? Qt::Alignment() : Qt::AlignTop);
	ui->analysisControlBar->setMaximumWidth(dockOnRight
		? QWIDGETSIZE_MAX : analysisControlBarWidth);

	// The horizontal graph asks for 960px, which is a useful bottom-dock hint
	// but a disastrous right-dock width: QMainWindow otherwise grants almost
	// the whole 1024px window to it and leaves only a card sliver. Give a newly
	// right-docked graph a bounded, proportional starting width. Only do this
	// on an actual area change so a restored or manually dragged width remains
	// the user's choice.
	if (dockAreaChanged && dockOnRight)
	{
		const int minimumGraphDockWidth = 320;
		const int maximumGraphDockWidth = 480;
		const int filterWorkspaceFloor = 520;
		int preferredWidth = qBound(minimumGraphDockWidth, width() * 38 / 100,
			maximumGraphDockWidth);
		preferredWidth = qMin(preferredWidth,
			qMax(minimumGraphDockWidth, width() - filterWorkspaceFloor));
		resizeDocks({ ui->analysisDockWidget }, { preferredWidth }, Qt::Horizontal);
	}
	ui->analysisDockWidget->setVisible(graphFullscreen || graphWasShown);
	updateAnalysisDockFloor(dockExtra);
	if (PhoneLayout::active())
		applyPhoneGraphDock();

	setCurrentRenderMode(currentRenderMode);
}

QByteArray MainWindow::currentWindowState() const
{
	return saveState(kWindowStateVersion);
}

// A state saved while the dock could still be torn off may hold it as a window
// of its own. It can no longer be dragged back, so it is docked here; the
// applyRedesignPreferences that follows puts it in the chosen area.
void MainWindow::applyWindowState(const QByteArray& state)
{
	restoreState(state, kWindowStateVersion);
	if (ui->analysisDockWidget->isFloating())
		ui->analysisDockWidget->setFloating(false);
}

bool MainWindow::analysisControlsBesideGraph() const
{
	const Qt::DockWidgetArea area = dockWidgetArea(ui->analysisDockWidget);
	return area == Qt::TopDockWidgetArea || area == Qt::BottomDockWidgetArea;
}

int MainWindow::analysisDockExtra() const
{
	const QDockWidget* dock = ui->analysisDockWidget;
	if (analysisDockFloorHeight <= 0 || !isVisible() || graphFullscreen || dock->isHidden()
		|| !analysisControlsBesideGraph())
		return 0;
	return qMax(0, dock->height() - analysisDockFloorHeight);
}

// The analysis dock can be dragged down to its minimum size, and users park
// it there. That minimum is what the contents need: the control column of the
// active skin or the graph's own least height, whichever is taller. A fixed
// floor sized to the tallest skin left a blank band under every shorter
// column.
//
// What the user drags on top of the minimum is theirs. When the contents
// change height - another skin, the base-delay row that comes with phase and
// group delay - the dock keeps that extra and follows, so a dock parked at
// the minimum stays parked instead of growing with a taller column and
// keeping the height once the column is short again. The caller reads the
// extra (analysisDockExtra) before it changes the contents: showing a row
// already stretches a parked dock by the time this runs.
void MainWindow::updateAnalysisDockFloor(int extra)
{
	const int floorWidth = 296;
	QDockWidget* dock = ui->analysisDockWidget;
	dock->setMinimumSize(0, 0);
	// A row that was just hidden has not told its layout yet - a hidden
	// widget's geometry update stops at the widget - and the dock's contents
	// still carry the minimum their layout set with the row in it. Both
	// layouts work their sizes out again before the dock's is read.
	ui->analysisControlLayout->invalidate();
	ui->analysisControlLayout->activate();
	ui->analysisDockLayout->invalidate();
	ui->analysisDockLayout->activate();
	const QSize content = dock->minimumSizeHint();
	dock->setMinimumSize(qMax(floorWidth, content.width()), content.height());
	analysisDockFloorHeight = content.height();
	// Before the window is shown the docks have no sizes to keep.
	if (isVisible() && !graphFullscreen && !dock->isHidden() && analysisControlsBesideGraph()
		&& dock->height() != content.height() + extra)
		resizeDocks({ dock }, { content.height() + extra }, Qt::Vertical);
}

void MainWindow::restoreAnalysisDockHeight(const QVariant& stored)
{
	QDockWidget* dock = ui->analysisDockWidget;
	// The phone dock opens folded; its height is not a stored preference.
	if (PhoneLayout::active() || dock->isHidden() || !analysisControlsBesideGraph() || analysisDockFloorHeight <= 0)
		return;
	const int height = analysisDockFloorHeight
		+ EditorSettings::analysisDockExtraHeight(stored, dock->height(), analysisDockFloorHeight);
	if (dock->height() != height)
		resizeDocks({ dock }, { height }, Qt::Vertical);
}

void MainWindow::showEvent(QShowEvent* event)
{
	QMainWindow::showEvent(event);
	if (analysisDockHeightRestored)
		return;
	analysisDockHeightRestored = true;
	// Queued: the docks take the sizes of the stored arrangement in the layout
	// pass this show starts, and the height is read after it.
	QMetaObject::invokeMethod(this, [this]() {
		// The layout probe starts without the user's saved arrangement.
		QVariant stored(0);
		if (!analysisLayoutTestMode)
		{
			QSettings settings = EditorSettingsStore::openStore();
			stored = settings.value(QLatin1String(EditorSettings::Keys::AnalysisDockExtraHeight));
		}
		restoreAnalysisDockHeight(stored);
	}, Qt::QueuedConnection);
}

void MainWindow::setCurrentRenderMode(FilterTable::RenderMode mode)
{
	currentRenderMode = mode;
	for (int i = 0; i < ui->tabWidget->count(); i++)
	{
		FilterTable* filterTable = filterTableForTab(i);
		if (filterTable != nullptr)
			filterTable->setRenderMode(currentRenderMode);
	}
}

FilterTable* MainWindow::filterTableForTab(int tabIndex) const
{
	QScrollArea* scrollArea = qobject_cast<QScrollArea*>(ui->tabWidget->widget(tabIndex));
	if (scrollArea == nullptr)
		return nullptr;

	return qobject_cast<FilterTable*>(scrollArea->widget());
}

FilterTable* MainWindow::currentFilterTable() const
{
	return filterTableForTab(ui->tabWidget->currentIndex());
}

OpenDocument* MainWindow::documentForTab(int tabIndex) const
{
	QWidget* page = ui->tabWidget->widget(tabIndex);
	if (page == nullptr)
		return nullptr;
	for (const std::unique_ptr<OpenDocument>& document : documents)
	{
		if (document->page == page)
			return document.get();
	}
	return nullptr;
}

OpenDocument* MainWindow::documentForTable(const FilterTable* table) const
{
	for (const std::unique_ptr<OpenDocument>& document : documents)
	{
		if (document->table == table)
			return document.get();
	}
	return nullptr;
}

void MainWindow::showDocumentTitle(const OpenDocument& document)
{
	const int tabIndex = ui->tabWidget->indexOf(document.page);
	if (tabIndex < 0)
		return;
	const QString text = document.state.tabText();
	if (ui->tabWidget->tabText(tabIndex) != text)
		ui->tabWidget->setTabText(tabIndex, text);
	if (ui->tabWidget->tabToolTip(tabIndex) != document.state.path())
		ui->tabWidget->setTabToolTip(tabIndex, document.state.path());
	syncPhoneTitle();
}

void MainWindow::forEachFilterTable(const std::function<void(int, FilterTable*)>& visitor) const
{
	for (int i = 0; i < ui->tabWidget->count(); ++i)
	{
		if (FilterTable* filterTable = filterTableForTab(i))
			visitor(i, filterTable);
	}
}
