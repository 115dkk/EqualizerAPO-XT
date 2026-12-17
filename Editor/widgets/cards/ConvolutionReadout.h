/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <functional>
#include <QDir>
#include <QFileInfo>
#include <QToolButton>

#include "Editor/FilterTable.h"
#include "Editor/helpers/SndfilePath.h"
#include "audio/io/SndfileRAII.h"
#include "ConvolutionFileInfo.h"
#include "FileReferenceController.h"
#include "ReferenceCardView.h"

// audit #669 TD-40: each card supplies its own translation context.
struct ConvolutionReadoutText
{
	QString empty, unsupported, duration, samples, rate, mismatch, locate, locateTip, selectTip;
};

// A file the audio service cannot read, or one in a place it does not open,
// is offered for import (see updateFileInfo); the problem outranks the
// sample-rate warning on the status line.
inline void updateConvolutionReadout(FileReferenceController* reference, FilterTable* filterTable,
	ReferenceCardView* view, ReferenceCardState& shownState, QToolButton* chooseButton,
	QToolButton* importButton, unsigned deviceRate, const ConvolutionReadoutText& text,
	const std::function<void()>& refresh,
	const std::function<void(ReferenceCardState&, int)>& onChannels = {},
	const std::function<void(ReferenceCardState&)>& checkMapping = {},
	const std::function<void()>& onShown = {})
{
	const QString absolute = reference->resolvedAbsolutePath();
	ReferenceCardState state = reference->describe(text.empty);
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
			state.statusText = text.unsupported;
			state.statusSeverity = ReferenceCardState::Severity::Critical;
		}
		else
		{
			const int sampleRate = sfInfo.samplerate;
			const double lengthMs = ConvolutionFileInfo::durationMilliseconds(sfInfo.frames, sampleRate);
			state.readout << text.duration.arg(QString::number(lengthMs, 'f', 1))
				<< text.samples.arg(static_cast<qlonglong>(sfInfo.frames))
				<< text.rate.arg(sampleRate);
			if (onChannels)
				onChannels(state, sfInfo.channels);
			if (deviceRate != 0 && static_cast<unsigned>(sampleRate) != deviceRate)
			{
				state.statusText = text.mismatch.arg(deviceRate);
				state.statusSeverity = ReferenceCardState::Severity::Warning;
			}
			else if (checkMapping)
				checkMapping(state);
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
	chooseButton->setText(locate ? text.locate : QString());
	chooseButton->setToolTip(locate ? text.locateTip : text.selectTip);

	shownState = state;
	view->setState(state);
	importButton->setVisible(offerImport);
	if (onShown)
		onShown();
	// The presence answer (audit #467 TD-59) describes the card again.
	if (state.checking)
	{
		reference->askNothing();
		reference->askPresence(refresh);
	}
	else if (askAudioService)
		reference->askAudioService(state.fullPath, filterTable->getConfigPath(),
			[view, importButton, &shownState](const QString& problem) {
				if (problem.isEmpty())
					return;
				shownState.statusText = problem;
				shownState.statusSeverity = ReferenceCardState::Severity::Critical;
				view->setState(shownState);
				importButton->setVisible(true);
			});
	else
		reference->askNothing();
}
