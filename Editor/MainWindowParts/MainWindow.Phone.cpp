/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The phone shell around the same document, list and skins
	(docs/PhoneLayout.md). Everything here runs only while
	PhoneLayout::active(); the desktop window never reaches it.
*/

#include <memory>

#include <QAction>
#include <QActionGroup>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLineEdit>
#include <QLocale>
#include <QGuiApplication>
#include <QMimeData>
#include <QPointer>
#include <QDockWidget>
#include <QGridLayout>
#include <QMenuBar>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QTabBar>
#include <QToolBar>
#include <QVBoxLayout>

#include "Editor/MainWindowParts/OpenDocument.h"
#include "Editor/SkinManager.h"
#include "Editor/phone/AppUpdates.h"
#include "Editor/phone/BottomSheet.h"
#include "Editor/phone/PhoneAppBar.h"
#include "Editor/phone/PhoneGraphBar.h"
#include "Editor/phone/PhoneLayout.h"
#include "Editor/phone/PhoneMessage.h"
#include "Editor/phone/PhoneStyle.h"
#include "Editor/phone/ProcessingControl.h"
#include "Editor/skins/SkinThemeData.h"
#include "MainWindow.h"
#include "ui_MainWindow.h"

namespace
{
QString plainText(const QString& text)
{
	QString plain = text;
	plain.remove(QLatin1Char('&'));
	return plain.section(QLatin1Char('\t'), 0, 0);
}

// Takes a nested layout out of a grid without deleting it.
void takeNestedLayout(QGridLayout* grid, const QLayout* nested)
{
	for (int index = 0; index < grid->count(); ++index)
	{
		if (grid->itemAt(index)->layout() == nested)
		{
			grid->takeAt(index);
			return;
		}
	}
}

// An update waits for the user: offered, downloading, or downloaded.
bool phoneUpdateWaiting(const AppUpdates::Status& status)
{
	switch (status.state)
	{
	case AppUpdates::State::Available:
	case AppUpdates::State::Downloading:
	case AppUpdates::State::Ready:
	case AppUpdates::State::NeedsPermission:
		return true;
	default:
		return false;
	}
}

double phoneUpdateFraction(const AppUpdates::Status& status)
{
	return status.size > 0 ? qBound(0.0, double(status.done) / double(status.size), 1.0) : -1.0;
}

QString phoneUpdatePercent(const AppUpdates::Status& status)
{
	const double fraction = phoneUpdateFraction(status);
	return fraction < 0 ? QString() : QStringLiteral("%1%").arg(int(fraction * 100));
}

QString phoneUpdateFailure(const QString& reason)
{
	const char* text =
		reason == QLatin1String("network") ? QT_TRANSLATE_NOOP("MainWindow", "GitHub could not be reached. Check the connection and try again.") :
		reason == QLatin1String("rateLimited") ? QT_TRANSLATE_NOOP("MainWindow", "GitHub refused the check for now. Try again in an hour.") :
		reason == QLatin1String("notFound") ? QT_TRANSLATE_NOOP("MainWindow", "No Android version is published yet.") :
		reason == QLatin1String("badManifest") ? QT_TRANSLATE_NOOP("MainWindow", "The published update is incomplete, so it was not offered.") :
		reason == QLatin1String("storage") ? QT_TRANSLATE_NOOP("MainWindow", "There is not enough free storage for the download.") :
		reason == QLatin1String("damaged") ? QT_TRANSLATE_NOOP("MainWindow", "The download was damaged and was deleted.") :
		reason == QLatin1String("incompatible") ? QT_TRANSLATE_NOOP("MainWindow", "This copy of the app is signed with another key, so the update cannot replace it. Uninstall it and install the new version from the release page.") :
		QT_TRANSLATE_NOOP("MainWindow", "Android did not install the update.");
	return QCoreApplication::translate("MainWindow", text);
}
}

void MainWindow::setupPhoneShell()
{
	// No title strip, no window buttons, no menu bar, no toolbar: one app bar
	// and, while processing needs the user, one banner line under it.
	useCustomFrame = false;
	phoneProcessing = createProcessingControl(this);

	QWidget* top = new QWidget(this);
	top->setObjectName(QStringLiteral("PhoneShellTop"));
	QVBoxLayout* layout = new QVBoxLayout(top);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	phoneAppBar = new PhoneAppBar(phoneProcessing, ui->actionUndo, ui->actionRedo, top);
	phoneBanner = new ProcessingBanner(phoneProcessing, top);
	layout->addWidget(phoneAppBar);
	layout->addWidget(phoneBanner);

	// The menus stay alive as the source of the menu sheet's actions; their
	// bar is parked, hidden, in the shell (reparented first, so the main
	// window's layout lets go of it instead of deleting it).
	ui->menuBar->setParent(top);
	ui->menuBar->hide();
	setMenuWidget(top);

	ui->mainToolBar->hide();
	ui->mainToolBar->toggleViewAction()->setVisible(false);
	// No tab bar: the open files are a stack over home, and the app bar
	// names the one on top (syncPhoneTitle).
	ui->tabWidget->tabBar()->hide();

	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [this](const SkinTokens&) {
		for (int index = 0; index < ui->tabWidget->count(); ++index)
			dressPhoneScrollBars(qobject_cast<QScrollArea*>(ui->tabWidget->widget(index)));
	});
	connect(phoneAppBar, &PhoneAppBar::menuRequested, this, &MainWindow::openPhoneMenuSheet);
	connect(phoneAppBar, &PhoneAppBar::upRequested, this, &MainWindow::phoneGoUp);
	connect(phoneBanner, &ProcessingBanner::setUpShizukuRequested, phoneProcessing, &ProcessingControl::setUpShizuku);
	connect(phoneBanner, &ProcessingBanner::openShizukuRequested, phoneProcessing, &ProcessingControl::openShizuku);
	if (AppUpdates* updates = appUpdates())
		connect(updates, &AppUpdates::changed, this, &MainWindow::syncPhoneUpdateBadge);
	syncPhoneUpdateBadge();
	syncPhoneTitle();
}

void MainWindow::dressPhoneScrollBars(QScrollArea* area)
{
	if (area == nullptr)
		return;
	// A thin bar over the list's edge, no arrows, no trough: what a phone
	// shows while a list scrolls. Set on the bars themselves, so the rows in
	// the area (the Heritage rows above all) keep their style.
	const SkinTokens& tokens = SkinManager::instance()->tokens();
	const QColor ink(tokens.text);
	const QString thumb = QStringLiteral("rgba(%1, %2, %3, 0.35)").arg(ink.red()).arg(ink.green()).arg(ink.blue());
	area->verticalScrollBar()->setStyleSheet(QStringLiteral(
		"QScrollBar:vertical { width: 4px; background: transparent; border: none; margin: 0px; }"
		"QScrollBar::handle:vertical { background: %1; border: none; border-radius: 2px; min-height: 32px; }"
		"QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; border: none; background: none; }"
		"QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }").arg(thumb));
	area->horizontalScrollBar()->setStyleSheet(QStringLiteral(
		"QScrollBar:horizontal { height: 4px; background: transparent; border: none; margin: 0px; }"
		"QScrollBar::handle:horizontal { background: %1; border: none; border-radius: 2px; min-width: 32px; }"
		"QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; border: none; background: none; }"
		"QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }").arg(thumb));
}

// Home is the configuration folder's config.txt: the file the engine reads,
// and the one every other file is reached from (an Include card, or Open).
QString MainWindow::phoneHomePath() const
{
	return QDir::toNativeSeparators(configDir.absoluteFilePath(QStringLiteral("config.txt")));
}

bool MainWindow::isPhoneHome(const OpenDocument& document) const
{
	return DocumentPaths::sameFile(document.state.path(), phoneHomePath());
}

void MainWindow::syncPhoneTitle()
{
	if (phoneAppBar == nullptr)
		return;
	const int current = ui->tabWidget->currentIndex();
	const OpenDocument* document = documentForTab(current);
	const bool unsaved = document != nullptr && document->state.dirty();
	// Home's file name never changes and nothing can be done with it, so the
	// bar names the app there. A file name appears where it answers a
	// question: in any other file, with the way back.
	if (document == nullptr || isPhoneHome(*document))
	{
		phoneAppBar->showHome(unsaved);
		return;
	}
	// The bottom of the stack is home unless home was saved under another
	// name or is gone; going up then loads it, if it is there.
	const bool wayBack = current > 0 || QFileInfo::exists(phoneHomePath());
	phoneAppBar->showFile(document->state.title(), wayBack, unsaved);
}

void MainWindow::phoneGoUp()
{
	const int current = ui->tabWidget->currentIndex();
	const OpenDocument* document = documentForTab(current);
	if (document == nullptr || isPhoneHome(*document))
		return;
	const QString home = phoneHomePath();
	if (current == 0 && !QFileInfo::exists(home))
		return;
	// Leaving a file closes it. With unsaved changes the close asks first,
	// and Cancel stays in the file.
	QWidget* page = document->page;
	on_tabWidget_tabCloseRequested(current);
	if (ui->tabWidget->indexOf(page) >= 0)
		return;
	if (current > 0)
		ui->tabWidget->setCurrentIndex(current - 1);
	else
		load(home);
}

void MainWindow::phoneReturnTo(int tabIndex)
{
	// Opening a file that is already open goes back to it: the files opened
	// over it close from the top, each asking about its unsaved changes, and
	// a Cancel stops in that file.
	while (ui->tabWidget->count() - 1 > tabIndex)
	{
		const int top = ui->tabWidget->count() - 1;
		QWidget* page = ui->tabWidget->widget(top);
		on_tabWidget_tabCloseRequested(top);
		if (ui->tabWidget->indexOf(page) >= 0)
			return;
	}
	ui->tabWidget->setCurrentIndex(tabIndex);
}

void MainWindow::openPhoneMenuSheet()
{
	auto* sheet = new BottomSheet(this);
	sheet->setObjectName(QStringLiteral("PhoneMenuSheet"));
	auto addAction = [sheet](QAction* action) {
		if (action == nullptr || !action->isVisible())
			return;
		SheetRow* row = sheet->addRow(plainText(action->text()), [action]() { action->trigger(); });
		row->setEnabled(action->isEnabled());
	};
	const bool heritage = currentRenderMode == FilterTable::LegacyEditor;

	// An update waiting for the user comes first: the menu button's dot
	// points at it, and the sheet opens on the first rows. Otherwise the
	// installed version sits under Help, at the end.
	AppUpdates* updates = appUpdates();
	const AppUpdates::Status updateStatus = updates != nullptr ? updates->status() : AppUpdates::Status();
	const bool updateOffered = updates != nullptr && updateStatus.state != AppUpdates::State::Unsupported;
	const bool updateWaiting = updateOffered && phoneUpdateWaiting(updateStatus);
	auto addUpdateRow = [this, sheet](const QString& detail) {
		SheetRow* row = sheet->addRow(tr("Updates"), [this]() { openPhoneUpdateSheet(); }, SheetRow::Trailing::Submenu);
		row->setObjectName(QStringLiteral("PhoneMenuUpdatesRow"));
		row->setDetail(detail);
	};
	if (updateWaiting)
		addUpdateRow(tr("%1 available").arg(updateStatus.offer));

	sheet->addSection(plainText(ui->menuFile->title()));
	addAction(ui->actionNew);
	addAction(ui->actionOpen);
	const OpenDocument* document = documentForTab(ui->tabWidget->currentIndex());
	const bool unsaved = document != nullptr && document->state.dirty();
	// Instant mode saves every edit; Save has nothing to do until a save
	// failed or the document has no file yet.
	if (!instantModeCheckBox->isChecked() || unsaved)
		addAction(ui->actionSave);
	addAction(ui->actionSaveAs);

	sheet->addSection(plainText(ui->menuEdit->title()));
	// On a narrow phone undo and redo live here instead of in the bar.
	if (phoneAppBar->editInMenu())
	{
		for (QAction* action : { ui->actionUndo, ui->actionRedo })
		{
			if (action->isEnabled())
				addAction(action);
		}
	}
	addAction(ui->actionSelectAll);
	// The edit actions stay enabled on the desktop whatever is selected; the
	// sheet lists them only when they would act on something.
	FilterTable* table = currentFilterTable();
	const bool selection = table != nullptr && !table->getSelectedItems().isEmpty();
	const QClipboard* clipboard = QGuiApplication::clipboard();
	const bool pasteable = clipboard != nullptr && clipboard->mimeData() != nullptr
		&& (clipboard->mimeData()->hasText() || !clipboard->mimeData()->formats().isEmpty());
	for (QAction* action : { ui->actionCut, ui->actionCopy, ui->actionPaste, ui->actionDelete })
	{
		const bool applies = action == ui->actionPaste ? pasteable : selection;
		if (action->isEnabled() && applies)
			addAction(action);
	}

	sheet->addSection(plainText(ui->menuView->title()));
	sheet->addRow(tr("Skin"), [this]() { openPhoneSkinSheet(); }, SheetRow::Trailing::Submenu);
	if (!heritage && darkThemeAction != nullptr)
	{
		sheet->addSwitch(plainText(darkThemeAction->text()), darkThemeAction->isChecked(), [this](bool on) {
			darkThemeAction->setChecked(on);
		});
		sheet->addRow(tr("Knob gain range"), [this]() { openPhoneKnobRangeSheet(); }, SheetRow::Trailing::Submenu);
	}

	sheet->addSection(tr("Processing"));
	sheet->addSwitch(tr("Instant mode"), instantModeCheckBox->isChecked(), [this](bool on) {
		instantModeCheckBox->setChecked(on);
	});
	if (phoneProcessing != nullptr && phoneProcessing->hasResumeSetting())
	{
		// Processing the user left on comes back once the phone has restarted
		// and Shizuku runs again; the switch is on unless the user turns it off.
		sheet->addSwitch(tr("Turn back on after restart"), phoneProcessing->resumeAfterRestart(), [this](bool on) {
			if (phoneProcessing != nullptr)
				phoneProcessing->setResumeAfterRestart(on);
		});
	}

	// The row names the language in use; the heading says what it is.
	sheet->addSection(plainText(ui->menuLanguage->title()));
	QString languageName;
	for (QAction* action : ui->menuLanguage->actions())
	{
		if (action->isChecked())
			languageName = plainText(action->text());
	}
	if (languageName.isEmpty())
		languageName = plainText(ui->menuLanguage->title());
	sheet->addRow(languageName, [this]() { openPhoneLanguageSheet(); }, SheetRow::Trailing::Submenu);

	sheet->addSection(tr("Help"));
	addAction(ui->actionReportProblem);
	if (updateOffered && !updateWaiting)
		addUpdateRow(updateStatus.installed);
	sheet->open();
}

void MainWindow::syncPhoneUpdateBadge()
{
	if (phoneAppBar == nullptr)
		return;
	AppUpdates* updates = appUpdates();
	const bool waiting = updates != nullptr && phoneUpdateWaiting(updates->status());
	phoneAppBar->setMenuBadge(waiting, waiting ? tr("update available") : QString());
}

void MainWindow::openPhoneUpdateSheet()
{
	AppUpdates* updates = appUpdates();
	if (updates == nullptr)
		return;
	auto* sheet = new BottomSheet(this);
	sheet->setObjectName(QStringLiteral("PhoneUpdateSheet"));
	sheet->setTitle(tr("Updates"));
	// The rows follow the updater while the sheet is open. A download only
	// moves its bar; anything else lays the rows out again.
	struct View
	{
		AppUpdates::State state = AppUpdates::State::Idle;
		bool built = false;
		QPointer<SheetProgress> progress;
	};
	auto view = std::make_shared<View>();
	auto fill = [this, sheet, updates, view]() {
		const AppUpdates::Status status = updates->status();
		if (view->built && status.state == view->state && status.state == AppUpdates::State::Downloading && view->progress)
		{
			view->progress->setProgress(phoneUpdateFraction(status), phoneUpdatePercent(status));
			return;
		}
		view->built = true;
		view->state = status.state;
		view->progress = nullptr;
		sheet->clearRows();
		// The installed version, quietly; the rows are what can be done.
		sheet->setTitleHint(tr("Installed %1").arg(status.installed));
		const QString size = QLocale().formattedDataSize(status.size, 0, QLocale::DataSizeSIFormat);
		auto keepOpen = [](const std::function<void()>& action) {
			return [action]() { action(); return false; };
		};
		switch (status.state)
		{
		case AppUpdates::State::Idle:
			sheet->addCheckedAction(tr("Check for updates"), keepOpen([updates]() { updates->check(); }));
			break;
		case AppUpdates::State::Checking:
			sheet->addProgress(tr("Checking for updates"))->setProgress(-1.0, QString());
			break;
		case AppUpdates::State::UpToDate:
			sheet->addNote(status.lastCheck.isValid()
				? tr("This is the newest version (checked %1).").arg(QLocale().toString(status.lastCheck.time(), QLocale::ShortFormat))
				: tr("This is the newest version."));
			sheet->addCheckedAction(tr("Check again"), keepOpen([updates]() { updates->check(); }));
			break;
		case AppUpdates::State::Available:
			sheet->addCheckedAction(tr("Download %1").arg(status.offer), keepOpen([updates]() { updates->download(); }))
				->setDetail(size);
			break;
		case AppUpdates::State::Downloading:
			view->progress = sheet->addProgress(tr("Downloading %1").arg(status.offer));
			view->progress->setProgress(phoneUpdateFraction(status), phoneUpdatePercent(status));
			sheet->addCheckedAction(tr("Cancel"), keepOpen([updates]() { updates->cancel(); }));
			break;
		case AppUpdates::State::Ready:
			sheet->addCheckedAction(tr("Install %1").arg(status.offer), keepOpen([updates]() { updates->install(); }));
			// Replacing the app ends its processes, the processing one too.
			sheet->addText(phoneProcessing != nullptr && phoneProcessing->state() == ProcessingControl::State::On
				? tr("Android asks you to confirm. Processing stops while the app is replaced; turn it on again afterwards.")
				: tr("Android asks you to confirm."));
			break;
		case AppUpdates::State::NeedsPermission:
			sheet->addCheckedAction(tr("Open settings"), keepOpen([updates]() { updates->install(); }));
			sheet->addText(tr("Android has to allow EqualizerAPO-XT to install updates. Turn on the switch in the settings that open, then come back."));
			break;
		case AppUpdates::State::Installing:
			sheet->addProgress(tr("Installing %1").arg(status.offer))->setProgress(-1.0, QString());
			break;
		case AppUpdates::State::Failed:
			// The action first, then why, as in the other states.
			if (!status.offer.isEmpty() && status.reason != QLatin1String("incompatible"))
				sheet->addCheckedAction(tr("Download %1 again").arg(status.offer), keepOpen([updates]() { updates->download(); }))
					->setDetail(size);
			else
				sheet->addCheckedAction(tr("Try again"), keepOpen([updates]() { updates->check(); }));
			sheet->addText(phoneUpdateFailure(status.reason));
			break;
		case AppUpdates::State::Unsupported:
			break;
		}
		sheet->addSwitch(tr("Check for updates automatically"), status.autoCheck, [updates](bool on) {
			updates->setAutoCheck(on);
		});
		sheet->refit();
	};
	connect(updates, &AppUpdates::changed, sheet, fill);
	fill();
	sheet->open();
}

void MainWindow::openPhoneSkinSheet()
{
	auto* sheet = new BottomSheet(this);
	sheet->setObjectName(QStringLiteral("PhoneSkinSheet"));
	sheet->setTitle(tr("Skin"));
	const bool heritage = currentRenderMode == FilterTable::LegacyEditor;
	// The skin is chosen in the presentation the user keeps: a phone shows
	// rows as cards, but the stored choice stays rows if it was rows.
	const FilterTable::RenderMode keep = currentRenderMode == FilterTable::ModernRows
		? FilterTable::ModernRows : FilterTable::ModernCards;
	for (const QString& id : SkinThemeData::ids())
	{
		QAction* target = nullptr;
		QAction* cardsFallback = nullptr;
		for (QAction* action : interfaceModeActionGroup->actions())
		{
			const QVariantMap choice = action->data().toMap();
			if (choice.value(QStringLiteral("skin")).toString() != id)
				continue;
			const auto mode = static_cast<FilterTable::RenderMode>(choice.value(QStringLiteral("mode")).toInt());
			if (mode == keep)
				target = action;
			if (mode == FilterTable::ModernCards)
				cardsFallback = action;
		}
		if (target == nullptr)
			target = cardsFallback;
		if (target == nullptr)
			continue;
		sheet->addRow(interfaceSkinName(id), [target]() { target->trigger(); },
			SheetRow::Trailing::Check, !heritage && id == skinId);
	}
	for (QAction* action : interfaceModeActionGroup->actions())
	{
		const QVariantMap choice = action->data().toMap();
		if (static_cast<FilterTable::RenderMode>(choice.value(QStringLiteral("mode")).toInt()) == FilterTable::LegacyEditor)
			sheet->addRow(plainText(action->text()), [action]() {
				if (!action->isChecked())
					action->trigger();
			}, SheetRow::Trailing::Check, heritage);
	}
	sheet->open();
}

void MainWindow::openPhoneKnobRangeSheet()
{
	if (knobRangeActionGroup == nullptr)
		return;
	syncKnobRangeActions();
	auto* sheet = new BottomSheet(this);
	sheet->setTitle(tr("Knob gain range"));
	// The presets only: Custom... asks for a number in a desktop input dialog.
	for (QAction* action : knobRangeActionGroup->actions())
		if (action->data().toDouble() != 0.0)
			sheet->addRow(plainText(action->text()), [action]() { action->trigger(); },
			SheetRow::Trailing::Check, action->isChecked());
	sheet->open();
}

void MainWindow::openPhoneLanguageSheet()
{
	auto* sheet = new BottomSheet(this);
	sheet->setTitle(plainText(ui->menuLanguage->title()));
	for (QAction* action : ui->menuLanguage->actions())
	{
		if (action->isSeparator() || !action->isVisible())
			continue;
		sheet->addRow(plainText(action->text()), [action]() {
			if (!action->isChecked())
				action->trigger();
		}, SheetRow::Trailing::Check, action->isChecked());
	}
	sheet->open();
}

void MainWindow::setupPhoneGraphDock()
{
	// The dock stays a QDockWidget at the bottom edge; on a phone its title is
	// a 48 px bar and its contents fold away under it.
	phoneGraphBar = new PhoneGraphBar(ui->analysisDockWidget);
	phoneGraphBar->setTexts(tr("Graph"), ui->peakGainLabel->text());
	ui->analysisDockWidget->setTitleBarWidget(phoneGraphBar);
	connect(phoneGraphBar, &QAbstractButton::clicked, this, [this]() {
		phoneGraphExpanded = !phoneGraphExpanded;
		applyPhoneGraphDock();
	});
	auto* back = new QShortcut(QKeySequence(Qt::Key_Back), this);
	// Back folds the graph first, then leaves the file for the one under it.
	connect(back, &QShortcut::activated, this, [this]() {
		if (phoneGraphExpanded)
			phoneGraphBar->click();
		else
			phoneGoUp();
	});

	// The plot on top, full width; under it the metric switch, the source
	// fields in a two-column grid, then the readouts. The dock is always at
	// the bottom, so the position field has nothing to choose.
	ui->analysisDockLayout->removeWidget(eqGraphView);
	ui->analysisDockLayout->insertWidget(0, eqGraphView, 1);
	eqGraphView->setMinimumHeight(200);

	QGridLayout* grid = ui->analysisControlLayout;
	const QList<QWidget*> moved = { ui->analysisMetricSegment, ui->startFromLabel, ui->startFromComboBox,
		ui->analysisChannelLabel, ui->analysisChannelComboBox, ui->resolutionLabel, ui->resolutionSpinBox,
		ui->includeBaseDelayCheckBox, ui->graphPositionLabel, ui->graphPositionComboBox };
	for (QWidget* widget : moved)
		grid->removeWidget(widget);
	takeNestedLayout(grid, ui->peakLatencyRow);
	takeNestedLayout(grid, ui->initCpuRow);
	ui->graphPositionLabel->hide();
	ui->graphPositionComboBox->hide();
	// Two columns, caption and field: a skin's field floor (a combo box is
	// never narrower than its sheet says) leaves no room for four.
	grid->addWidget(ui->analysisMetricSegment, 0, 0, 1, 2);
	grid->addWidget(ui->startFromLabel, 1, 0);
	grid->addWidget(ui->startFromComboBox, 1, 1);
	grid->addWidget(ui->analysisChannelLabel, 2, 0);
	grid->addWidget(ui->analysisChannelComboBox, 2, 1);
	grid->addWidget(ui->resolutionLabel, 3, 0);
	grid->addWidget(ui->resolutionSpinBox, 3, 1);
	grid->addWidget(ui->includeBaseDelayCheckBox, 4, 0, 1, 2);
	grid->addLayout(ui->peakLatencyRow, 5, 0, 1, 2);
	grid->addLayout(ui->initCpuRow, 6, 0, 1, 2);
	grid->setColumnStretch(1, 1);
	// The fields are a line of text like the card fields (PhoneStyle), held
	// again whenever the skin changes the line, and stacked as a card body
	// stacks its fields.
	grid->setVerticalSpacing(6);
	auto holdFields = [this]() {
		for (QWidget* field : { static_cast<QWidget*>(ui->startFromComboBox),
			static_cast<QWidget*>(ui->analysisChannelComboBox), static_cast<QWidget*>(ui->resolutionSpinBox) })
			PhoneStyle::holdControlHeight(field);
	};
	holdFields();
	connect(SkinManager::instance(), &SkinManager::skinChanged, this, [holdFields](const SkinTokens&) { holdFields(); });
	for (QComboBox* combo : { ui->startFromComboBox, ui->analysisChannelComboBox })
	{
		combo->setAccessibleName(plainText(combo == ui->startFromComboBox
			? ui->startFromLabel->text() : ui->analysisChannelLabel->text()));
		BottomSheet::routeComboBox(combo);
	}
	// The resolution moves in powers of two; a tap opens them as a sheet.
	ui->resolutionSpinBox->setAccessibleName(plainText(ui->resolutionLabel->text()));
	QList<int> resolutions;
	for (qint64 value = ui->resolutionSpinBox->minimum(); value <= ui->resolutionSpinBox->maximum(); value *= 2)
		resolutions.append(static_cast<int>(value));
	BottomSheet::routeSpinBox(ui->resolutionSpinBox, resolutions);
}

void MainWindow::applyPhoneGraphDock()
{
	if (phoneGraphBar == nullptr)
		return;
	ui->analysisDockLayout->setDirection(QBoxLayout::TopToBottom);
	QSizePolicy controlPolicy = ui->analysisControlBar->sizePolicy();
	controlPolicy.setHorizontalPolicy(QSizePolicy::Expanding);
	controlPolicy.setVerticalPolicy(QSizePolicy::Fixed);
	ui->analysisControlBar->setSizePolicy(controlPolicy);
	ui->analysisDockLayout->setAlignment(ui->analysisControlBar, Qt::Alignment());
	ui->analysisControlBar->setMaximumWidth(QWIDGETSIZE_MAX);
	ui->analysisDockWidget->setVisible(true);
	// Folded by height, not hidden: a hidden content widget gives the dock a
	// maximum width of its title, and the bar would stop short of the edge.
	ui->dockWidgetContents->setMaximumHeight(phoneGraphExpanded ? QWIDGETSIZE_MAX : 0);
	phoneGraphBar->setExpanded(phoneGraphExpanded);
	updateAnalysisDockFloor(0);
	if (phoneGraphExpanded && isVisible())
	{
		const int half = (height() - (menuWidget() != nullptr ? menuWidget()->height() : 0)) / 2;
		resizeDocks({ ui->analysisDockWidget }, { qMax(analysisDockFloorHeight, half) }, Qt::Vertical);
	}
	if (phoneGraphExpanded)
		startAnalysis();
}

QFileInfoList MainWindow::phoneConfigFiles() const
{
	// The configuration folder only, newest first: no navigation, no paths.
	return QDir(configDir.absolutePath()).entryInfoList({ QStringLiteral("*.txt") }, QDir::Files, QDir::Time);
}

void MainWindow::openPhoneFileSheet()
{
	auto* sheet = new BottomSheet(this);
	sheet->setObjectName(QStringLiteral("PhoneFileSheet"));
	sheet->setTitle(tr("Open file"));
	const QFileInfoList files = phoneConfigFiles();
	if (files.isEmpty())
		sheet->addNote(tr("There are no configuration files yet."));
	for (const QFileInfo& file : files)
	{
		const QString path = file.absoluteFilePath();
		SheetRow* row = sheet->addRow(file.fileName(), [this, path]() { load(path); });
		row->setDetail(QLocale().toString(file.lastModified(), QLocale::ShortFormat));
	}
	sheet->open();
}

QString MainWindow::askPhoneSavePath(const QString& currentName)
{
	auto* sheet = new BottomSheet(this);
	sheet->setObjectName(QStringLiteral("PhoneSaveAsSheet"));
	sheet->setTitle(tr("Save file as"));
	auto* name = new QLineEdit(currentName);
	name->setObjectName(QStringLiteral("PhoneSaveName"));
	name->setPlaceholderText(tr("File name"));
	sheet->addWidget(name);
	PhoneStyle::holdControlHeight(name);
	QString chosen;
	const QDir folder(configDir.absolutePath());
	sheet->addCheckedAction(plainText(ui->actionSave->text()), [this, name, folder, &chosen]() {
		QString fileName = name->text().trimmed();
		// A name, not a path: the file goes into the configuration folder.
		fileName.replace(QLatin1Char('/'), QLatin1Char('_')).replace(QLatin1Char('\\'), QLatin1Char('_'));
		if (fileName.isEmpty() || fileName == QLatin1String(".txt"))
		{
			name->setFocus();
			return false;
		}
		if (!fileName.endsWith(QLatin1String(".txt"), Qt::CaseInsensitive))
			fileName += QLatin1String(".txt");
		const QString path = folder.filePath(fileName);
		if (QFileInfo::exists(path) && PhoneMessage::ask(this, tr("Save file as"),
			tr("%1 already exists. Replace it?").arg(fileName), QString(),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
			return false;
		chosen = path;
		return true;
	});
	const QFileInfoList files = phoneConfigFiles();
	if (!files.isEmpty())
		sheet->addSection(tr("Configuration files"));
	for (const QFileInfo& file : files)
	{
		const QString fileName = file.fileName();
		// A tap takes the name into the field; Save still decides.
		SheetRow* row = sheet->addCheckedAction(fileName, [name, fileName]() {
			name->setText(fileName);
			return false;
		});
		row->setDetail(QLocale().toString(file.lastModified(), QLocale::ShortFormat));
	}
	sheet->exec();
	return chosen;
}

ProcessingControl* MainWindow::Probe::processingControl() const
{
	return mainWindow.phoneProcessing;
}

void MainWindow::Probe::setPhoneGraphExpanded(bool expanded)
{
	if (mainWindow.phoneGraphBar != nullptr && mainWindow.phoneGraphExpanded != expanded)
		mainWindow.phoneGraphBar->click();
}
