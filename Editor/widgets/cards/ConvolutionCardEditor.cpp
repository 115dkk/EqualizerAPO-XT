/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/helpers/SndfilePath.h"
#include "ConvolutionCardEditor.h"

#include <memory>

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QToolButton>

#define WIN32_LEAN_AND_MEAN
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "devices/AbstractAPOInfo.h"
#include "Editor/FilterTable.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "Editor/helpers/GUIHelper.h"
#include "ConvolutionFileInfo.h"
#include "ReferenceCardView.h"
#include "FileReferenceController.h"
#include "filters/ConvolutionCommand.h"
#include "services/registry/IRegistry.h"
#include "audio/io/SndfileRAII.h"

ConvolutionCardEditor::ConvolutionCardEditor(FilterTable* filterTable, const QString& path, QWidget* parent)
	: IFilterGUI(parent), filterTable(filterTable),
	  reference(new FileReferenceController(ReferenceCardKind::Convolution, path, this))
{
	setObjectName(QStringLiteral("ConvolutionCardEditor"));
	setAttribute(Qt::WA_StyledBackground, true);
	reference->attach(filterTable != nullptr
			? std::function<QString()>([filterTable]() { return filterTable->getConfigPath(); })
			: std::function<QString()>(),
		[this]() {
			updateFileInfo();
			emit updateModel();
		});

	QHBoxLayout* layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	view = SkinManager::instance()->createReferenceCardView(ReferenceCardKind::Convolution, this);
	connect(view, SIGNAL(pathCommitted(QString)), this, SLOT(pathCommitted(QString)));
	layout->addWidget(view);

	const SkinTokens& tokens = SkinManager::instance()->tokens();
	const QColor actionColor(tokens.text);

	chooseButton = new QToolButton(view);
	chooseButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	chooseButton->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/folder-open.svg"), actionColor, 18));
	connect(chooseButton, SIGNAL(clicked()), this, SLOT(chooseFile()));
	view->addActionButton(ReferenceCardView::ActionRole::Browse, chooseButton);

	importButton = new QToolButton(view);
	importButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	importButton->setIcon(GUIHelper::tintedIcon(QStringLiteral(":/icons/modern/import.svg"), actionColor, 18));
	importButton->setToolTip(tr("Copy this file into the config directory"));
	importButton->setVisible(false);
	connect(importButton, SIGNAL(clicked()), this, SLOT(importToConfig()));
	view->addActionButton(ReferenceCardView::ActionRole::Import, importButton);

	// No in-body path pencil: it duplicated the header's raw-line editor and
	// read as "edit this file". Browse is the path affordance here.

	// Let the active skin decorate this convolution body (the row is recreated on
	// skin switches, so construction is the only moment needed).
	CommandRowInfo rowInfo;
	rowInfo.type = filterCardKindType(FilterCardKind::Convolution);
	rowInfo.command = QStringLiteral("convolution");
	SkinManager::instance()->prepareCommandRow(rowInfo, nullptr, nullptr, this);

	updateFileInfo();
}

void ConvolutionCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("Convolution");

	ConvolutionCommand cmd;
	cmd.path = reference->writtenPath().toStdWString();
	parameters = QString::fromStdWString(cmd.serialize());
}

void ConvolutionCardEditor::chooseFile()
{
	reference->chooseFile(this, tr("Select impulse response file"),
		tr("Impulse response (*.wav *.flac *.ogg)"));
}

void ConvolutionCardEditor::pathCommitted(const QString& text)
{
	reference->commitWrittenPath(text);
}

void ConvolutionCardEditor::importToConfig()
{
	reference->importIntoConfigDirectory(this);
}

// The selected device's rate (0 without one): the device the configuration is
// edited for. MultiConvolutionCardEditor asks the same (audit #467 TD-79).
unsigned ConvolutionCardEditor::currentDeviceSampleRate() const
{
	return filterTable == nullptr ? 0 : filterTable->deviceSampleRate();
}

void ConvolutionCardEditor::updateFileInfo()
{
	const QString absolute = reference->resolvedAbsolutePath();
	ReferenceCardState state = reference->describe(tr("No file selected"));
	bool offerImport = false;
	bool askAudioService = false;
	// The readout and the audio-service question need the file; while the
	// card is checking whether it exists, neither is asked.
	if (!state.missing && !state.checking)
	{
		QFileInfo fileInfo(absolute);
			// Impulse-response readout. The Editor runs as the interactive user,
			// so it usually reads the file even when the audio service cannot;
			// the readout stays visible next to any permission status below.
			SF_INFO sfInfo = {};
			sndfile::Handle file(openSndfile(state.fullPath, SFM_READ, &sfInfo));
			if (!file)
			{
				state.statusText = tr("Unsupported file format");
				state.statusSeverity = ReferenceCardState::Severity::Critical;
			}
			else
			{
				const int sampleRate = sfInfo.samplerate;
				const double lengthMs = ConvolutionFileInfo::durationMilliseconds(sfInfo.frames, sampleRate);
				state.readout << tr("%1 ms").arg(QString::number(lengthMs, 'f', 1))
					<< tr("%1 samples").arg(static_cast<qlonglong>(sfInfo.frames))
					<< tr("%1 Hz").arg(sampleRate);
				const unsigned deviceRate = currentDeviceSampleRate();
				if (deviceRate != 0 && static_cast<unsigned>(sampleRate) != deviceRate)
				{
					state.statusText = tr("Sample rate does not match the device (%1 Hz)").arg(deviceRate);
					state.statusSeverity = ReferenceCardState::Severity::Warning;
				}
			}

			// The audio service only holds rights inside the config directory, so
			// a file it cannot read, or one in a place it does not open (a share,
			// a link to one), is offered for import; a readable file that
			// merely lives elsewhere is offered too, since copying it in keeps the
			// config self-contained. The offscreen gallery renders synthetic
			// files with no meaningful ACL story - its policy skips the probe.
			if (FileReferenceController::checksAudioService())
			{
				// The audio-service verdict arrives later (showAudioServiceProblem);
				// where the file lives is a path comparison, answered now.
				askAudioService = true;
				const QString configDir = QDir::cleanPath(QFileInfo(filterTable->getConfigPath()).absolutePath());
				const QString fileDir = QDir::cleanPath(fileInfo.absolutePath());
				if (!configDir.isEmpty() && !fileDir.startsWith(configDir, Qt::CaseInsensitive))
					offerImport = true;
			}
	}

	const bool locate = state.missing && !reference->writtenPath().isEmpty();
	chooseButton->setText(locate ? tr("Locate...") : QString());
	chooseButton->setToolTip(locate ? tr("Locate the missing file") : tr("Select impulse response file"));

	shownState = state;
	view->setState(state);
	importButton->setVisible(offerImport);
	// The presence answer (audit #467 TD-59) describes the card again.
	if (state.checking)
	{
		reference->askNothing();
		reference->askPresence([this]() { updateFileInfo(); });
	}
	else if (askAudioService)
		reference->askAudioService(state.fullPath, filterTable->getConfigPath(),
			[this](const QString& problem) { showAudioServiceProblem(problem); });
	else
		reference->askNothing();
}

// A file the audio service cannot read, or one in a place it does not open,
// is offered for import (see updateFileInfo); the problem outranks the
// sample-rate warning on the status line.
void ConvolutionCardEditor::showAudioServiceProblem(const QString& problem)
{
	if (problem.isEmpty())
		return;
	shownState.statusText = problem;
	shownState.statusSeverity = ReferenceCardState::Severity::Critical;
	view->setState(shownState);
	importButton->setVisible(true);
}

#include "FilterCardEditorRegistry.h"
#include "filters/ConvolutionCommand.h"

REGISTER_FILTER_CARD_EDITOR(Convolution, [](FilterTable* filterTable, const QString& command, const QString& parameters) -> IFilterGUI* {
	// ConvolutionCommand owns the line grammar; the path it yields preserves
	// the author's quotes/variables so store() round-trips the config text. A
	// key the parser rejects (only "Convolution" exactly runs, unlike the
	// numbered Filter form) must fall through instead of opening a card with an
	// empty path, which the first interaction would write back over the line.
	ConvolutionCommand cmd;
	if (!ConvolutionCommand::parse(command.trimmed().toStdWString(), parameters.toStdWString(), cmd))
		return nullptr;
	return new ConvolutionCardEditor(filterTable, QString::fromStdWString(cmd.path));
})
