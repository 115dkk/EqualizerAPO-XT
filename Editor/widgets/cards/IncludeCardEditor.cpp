/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The Include row's body: a reference card presenting the included
	configuration as a named entity. The editor owns the
	behavior - path resolution, the file dialog, the jump into the included
	config, dependency import - and renders through the active skin's
	ReferenceCardView, so each skin answers the same reference in its own
	grammar. The pencil edits the *file* (it opens the included config in the
	editor, same as clicking the name); the reference itself is changed
	through Browse/Locate. Inline path-text editing is intentionally not
	offered here - an edit affordance that rewrote the raw config line
	instead of opening the file contradicted the card's own grammar.
*/

#include "IncludeCardEditor.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QMessageBox>
#include <QToolButton>

#define WIN32_LEAN_AND_MEAN
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "Editor/FilterTable.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "platform/qt/TintedIcon.h"
#include "Editor/import/ConfigDependencyScanner.h"
#include "Editor/import/ImportDialog.h"
#include "Editor/import/ImportExecutor.h"
#include "ReferenceCardView.h"
#include "FileReferenceController.h"
#include "services/registry/IRegistry.h"

IncludeCardEditor::IncludeCardEditor(FilterTable* filterTable, const QString& path, QWidget* parent)
	: IFilterGUI(parent), filterTable(filterTable),
	  reference(new FileReferenceController(ReferenceCardKind::Include, path, this))
{
	setObjectName(QStringLiteral("IncludeCardEditor"));
	setProperty("cardRole", QStringLiteral("root"));
	setAttribute(Qt::WA_StyledBackground, true);

	QHBoxLayout* layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	view = SkinManager::instance()->createReferenceCardView(ReferenceCardKind::Include, this);
	rowBody.reference = view;
	connect(view, &ReferenceCardView::nameActivated, this, &IncludeCardEditor::openFile);
	connect(view, &ReferenceCardView::pathCommitted, this, &IncludeCardEditor::pathCommitted);
	layout->addWidget(view);

	const SkinTokens& tokens = SkinManager::instance()->tokens();
	const QColor actionColor(tokens.text);

	chooseButton = new QToolButton(view);
	chooseButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	chooseButton->setIcon(TintedIcon::make(QStringLiteral(":/icons/modern/folder-open.svg"), actionColor, 18));
	connect(chooseButton, &QToolButton::clicked, this, &IncludeCardEditor::chooseFile);
	view->addActionButton(ReferenceCardView::ActionRole::Browse, chooseButton);

	importButton = new QToolButton(view);
	importButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	importButton->setIcon(TintedIcon::make(QStringLiteral(":/icons/modern/import.svg"), actionColor, 18));
	importButton->setToolTip(tr("Copy this file and its dependencies into the config directory"));
	importButton->setVisible(false);
	connect(importButton, &QToolButton::clicked, this, &IncludeCardEditor::importToConfig);
	view->addActionButton(ReferenceCardView::ActionRole::Import, importButton);

	editButton = new QToolButton(view);
	editButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	editButton->setIcon(TintedIcon::make(QStringLiteral(":/icons/modern/pencil.svg"), actionColor, 18));
	editButton->setToolTip(tr("Edit the included file in the editor"));
	connect(editButton, &QToolButton::clicked, this, &IncludeCardEditor::openFile);
	view->addActionButton(ReferenceCardView::ActionRole::OpenTarget, editButton);

	// Let the active skin decorate this Include body (the row is recreated on
	// skin switches, so construction is the only moment needed).
	CommandRowInfo rowInfo;
	rowInfo.type = filterCardKindType(FilterCardKind::Include);
	rowInfo.command = QStringLiteral("include");
	SkinManager::instance()->prepareCommandRow(rowInfo, nullptr, nullptr, this);

	updateFileInfo();
}

void IncludeCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Include");
	parameters = reference->writtenPath();
}

void IncludeCardEditor::chooseFile()
{
	if (filterTable == nullptr)
		return;

	QFileInfo fileInfo(filterTable->getConfigPath());
	QDir configDir = fileInfo.absoluteDir();
	if (!reference->writtenPath().isEmpty())
		fileInfo = currentFileInfo();

	const QString selected = reference->chooseExistingFile(
		this, tr("Include file"), fileInfo.absolutePath(),
		tr("E-APO configurations (*.txt)"), configDir.absolutePath(),
		reference->writtenPath().isEmpty() ? QString() : fileInfo.fileName());
	if (!selected.isEmpty())
	{
		updateFileInfo();
		emit updateModel();
	}
}

void IncludeCardEditor::openFile()
{
	if (filterTable == nullptr || reference->writtenPath().isEmpty())
		return;

	filterTable->openConfig(currentFileInfo().absoluteFilePath());
}

void IncludeCardEditor::pathCommitted(const QString& text)
{
	reference->setWrittenPath(text);
	updateFileInfo();
	emit updateModel();
}

// The file the engine includes for this line: the text read by the rule
// every file a line names shares (audit #348 A1), so quotes and %VARIABLES%
// mean here what they mean to the engine.
QFileInfo IncludeCardEditor::currentFileInfo() const
{
	reference->resolveAgainstConfig(filterTable != nullptr ? filterTable->getConfigPath() : QString());
	return QFileInfo(reference->resolvedPath());
}

void IncludeCardEditor::updateFileInfo()
{
	const QFileInfo fileInfo = currentFileInfo();
	reference->setResolvedPath(fileInfo.absoluteFilePath());
	ReferenceCardState state = reference->describe(tr("No file selected"));
	// Opening the included file needs it to exist, which is not known while
	// the card is checking.
	if (!state.missing && !state.checking)
		state.nameClickable = true;

	// The Browse button doubles as the Locate recovery entry while the
	// reference is broken; the label is the affordance.
	const bool locate = state.missing && !reference->writtenPath().isEmpty();
	chooseButton->setText(locate ? tr("Locate...") : QString());
	chooseButton->setToolTip(locate ? tr("Locate the missing file") : tr("Choose include file"));

	// Opening a reference that does not resolve would only produce an error;
	// while broken, recovery (Locate) is the offered action instead.
	editButton->setEnabled(!state.missing && !state.checking && !reference->writtenPath().isEmpty());

	shownState = state;
	view->setState(state);
	importButton->setVisible(false);
	// Whether the file exists is asked off the UI thread (audit #467 TD-59);
	// the answer describes the card again, and only a present file goes on
	// to the audio-service question.
	if (state.checking)
	{
		reference->askNothing();
		reference->askPresence([this]() { updateFileInfo(); });
	}
	// The audio-service verdict arrives later, off the UI thread (audit #467
	// TD-59); until then the card shows the file as fine.
	else if (!state.missing)
		reference->askAudioService(state.fullPath,
			filterTable != nullptr ? filterTable->getConfigPath() : QString(),
			[this](const QString& problem) { showAudioServiceProblem(problem); });
	else
		reference->askNothing();
}

// A file the audio service will not open is offered for import, and its name
// stops being a jump target.
void IncludeCardEditor::showAudioServiceProblem(const QString& problem)
{
	if (problem.isEmpty())
		return;
	shownState.statusText = problem;
	shownState.statusSeverity = ReferenceCardState::Severity::Critical;
	shownState.nameClickable = false;
	view->setState(shownState);
	importButton->setVisible(true);
}

void IncludeCardEditor::importToConfig()
{
	if (filterTable == nullptr)
		return;

	reference->setResolvedPath(currentFileInfo().absoluteFilePath());
	if (!reference->importIntoConfig(this, filterTable->getConfigPath()))
		return;
	// Kept aside: nothing below may rely on this card outliving its update.
	FilterTable* table = filterTable;
	const QVector<EqAPO::Import::PlacedFile> placed = reference->lastImport();
	updateFileInfo();
	emit updateModel();
	// A tab still showing the original included file would keep editing a
	// file the configuration no longer reads, and its rows would judge their
	// files from the original's folder: the copy works while the tab says
	// the audio service cannot read it. The window moves such a tab to the
	// copy (after this call returns, since it rebuilds that tab's rows).
	table->reportImportedFiles(placed);
}

#include "CardCreators.h"

IFilterGUI* CardEditors::createInclude(FilterTable* filterTable, const QString&, const QString& parameters)
{
	return new IncludeCardEditor(filterTable, parameters);
}
