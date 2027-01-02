/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ConvolutionReadout.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QToolButton>
#include <utility>

#include "audio/io/SndfileRAII.h"
#include "dsp/IrRateConversion.h"
#include "Editor/audio/SndfilePath.h"
#include "Editor/FilterTable.h"
#include "Editor/IFilterGUI.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "platform/qt/TintedIcon.h"
#include "BackgroundProbe.h"
#include "ConvolutionFileInfo.h"
#include "FileReferenceController.h"
#include "IrRateVerdict.h"

namespace
{
// The conversion the engine picks for the file at fullPath (described by
// info) played at deviceRate, from the shared cache, else read now for a
// small file, else asked on the background file thread: refresh runs on the
// UI thread once that verdict is in the cache, while the controller still
// exists, for every card that asked meanwhile. Until then, and for a file too
// large to read, the verdict is None.
// Call only for a pair irRateConversionSupported accepts.
IrConversionVerdict convertedIrVerdict(const QString& fullPath, const SF_INFO& info, unsigned deviceRate,
	FileReferenceController* reference, const std::function<void()>& refresh)
{
	if (!IrRateVerdict::readsSamples(info.frames, info.channels))
		return {};
	IrRateVerdict::Cache& cache = IrRateVerdict::Cache::shared();
	const QString key = IrRateVerdict::Cache::keyFor(fullPath,
		QFileInfo(fullPath).lastModified().toMSecsSinceEpoch(), deviceRate);
	if (const IrConversionVerdict* known = cache.find(key))
		return *known;
	if (static_cast<qint64>(info.frames) * info.channels <= IrRateVerdict::kForegroundSampleLimit)
	{
		const IrConversionVerdict verdict = IrRateVerdict::classifyFile(fullPath, deviceRate).value_or(IrConversionVerdict{});
		cache.store(key, verdict);
		return verdict;
	}
	// The card hears of the verdict only while its controller (a child of
	// the card) exists; the application owns the classification, so a card
	// closed meanwhile still ends it for the others.
	QPointer<FileReferenceController> alive(reference);
	const bool start = cache.wait(key, reference, [alive, refresh]() {
		if (alive && refresh)
			refresh();
	});
	if (start)
	{
		BackgroundProbe::runFor(BackgroundProbe::Kind::File, QCoreApplication::instance(),
			[fullPath, deviceRate]() {
				return IrRateVerdict::classifyFile(fullPath, deviceRate).value_or(IrConversionVerdict{});
			},
			[key](const IrConversionVerdict& verdict) { IrRateVerdict::Cache::shared().finish(key, verdict); });
	}
	return {};
}
}

// The strings of both cards stand in the Convolution card's translation
// context.
void buildConvolutionReadout(ConvolutionReadout& readout, IFilterGUI* card, FilterTable* filterTable,
	ReferenceCardKind kind, const QString& path, std::function<void()> refresh)
{
	FileReferenceController* reference = new FileReferenceController(kind, path, card);
	readout.filterTable = filterTable;
	readout.reference = reference;
	readout.refresh = std::move(refresh);
	reference->attach(filterTable != nullptr
			? std::function<QString()>([filterTable]() { return filterTable->getConfigPath(); })
			: std::function<QString()>(),
		[&readout, card]() {
			readout.refresh();
			emit card->updateModel();
		});

	readout.view = SkinManager::instance()->createReferenceCardView(kind, card);
	QObject::connect(readout.view, &ReferenceCardView::pathCommitted, card,
		[reference](const QString& text) { reference->commitWrittenPath(text); });

	// No in-body path pencil: it duplicated the header's raw-line editor and
	// read as "edit this file". Browse is the path affordance here.
	const QColor actionColor(SkinManager::instance()->tokens().text);
	readout.chooseButton = new QToolButton(readout.view);
	readout.chooseButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	readout.chooseButton->setIcon(TintedIcon::make(QStringLiteral(":/icons/modern/folder-open.svg"), actionColor, 18));
	QObject::connect(readout.chooseButton, &QToolButton::clicked, card, [reference, card]() {
		reference->chooseFile(card, QCoreApplication::translate("ConvolutionCardEditor", "Select impulse response file"),
			QCoreApplication::translate("ConvolutionCardEditor", "Impulse response (*.wav *.flac *.ogg)"));
	});
	readout.view->addActionButton(ReferenceCardView::ActionRole::Browse, readout.chooseButton);

	readout.importButton = new QToolButton(readout.view);
	readout.importButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	readout.importButton->setIcon(TintedIcon::make(QStringLiteral(":/icons/modern/import.svg"), actionColor, 18));
	readout.importButton->setToolTip(QCoreApplication::translate("ConvolutionCardEditor", "Copy this file into the config directory"));
	readout.importButton->setVisible(false);
	QObject::connect(readout.importButton, &QToolButton::clicked, card,
		[reference, card]() { reference->importIntoConfigDirectory(card); });
	readout.view->addActionButton(ReferenceCardView::ActionRole::Import, readout.importButton);
}

// A file the audio service cannot read, or one in a place it does not open,
// is offered for import; the problem outranks the
// sample-rate warning on the status line.
void updateConvolutionReadout(ConvolutionReadout& readout,
	const std::function<void(ReferenceCardState&, int)>& onChannels,
	const std::function<void(ReferenceCardState&)>& checkMapping,
	const std::function<void()>& onShown)
{
	FileReferenceController* reference = readout.reference;
	// The selected device's rate (0 without one): the device the
	// configuration is edited for.
	const unsigned deviceRate = readout.filterTable == nullptr ? 0 : readout.filterTable->deviceSampleRate();
	const QString milliseconds = QCoreApplication::translate("ConvolutionCardEditor", "%1 ms");
	const QString samples = QCoreApplication::translate("ConvolutionCardEditor", "%1 samples");
	const QString hertz = QCoreApplication::translate("ConvolutionCardEditor", "%1 Hz");
	const QString absolute = reference->resolvedAbsolutePath();
	ReferenceCardState state = reference->describe(QCoreApplication::translate("ConvolutionCardEditor", "No file selected"));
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
			state.statusText = QCoreApplication::translate("ConvolutionCardEditor", "Unsupported file format");
			state.statusSeverity = ReferenceCardState::Severity::Critical;
		}
		else
		{
			const int sampleRate = sfInfo.samplerate;
			const double lengthMs = ConvolutionFileInfo::durationMilliseconds(sfInfo.frames, sampleRate);
			// A file at another rate than the device that the engine converts
			// when it loads it shows both rates in the rate value; only a
			// pair the engine refuses keeps the warning.
			const bool otherRate = deviceRate != 0 && static_cast<unsigned>(sampleRate) != deviceRate;
			const bool converted = otherRate && irRateConversionSupported(sampleRate, deviceRate);
			state.readout << milliseconds.arg(QString::number(lengthMs, 'f', 1))
				<< samples.arg(static_cast<qlonglong>(sfInfo.frames))
				<< (converted
					? hertz.arg(QStringLiteral("%1 %2 %3").arg(sampleRate).arg(QChar(0x2192)).arg(deviceRate))
					: hertz.arg(sampleRate));
			if (converted)
			{
				const QString added = IrRateVerdict::addedMilliseconds(
					convertedIrVerdict(state.fullPath, sfInfo, deviceRate, reference, readout.refresh), deviceRate);
				if (!added.isEmpty())
					state.readout << QStringLiteral("+") + milliseconds.arg(added);
			}
			if (onChannels)
				onChannels(state, sfInfo.channels);
			if (otherRate && !converted)
			{
				state.statusText = QCoreApplication::translate("ConvolutionCardEditor", "Sample rate does not match the device (%1 Hz)").arg(deviceRate);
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
			// The audio-service verdict arrives later;
			// where the file lives is a path comparison, answered now.
			askAudioService = true;
			const QString configDir = QDir::cleanPath(QFileInfo(readout.filterTable->getConfigPath()).absolutePath());
			const QString fileDir = QDir::cleanPath(fileInfo.absolutePath());
			if (!configDir.isEmpty() && !fileDir.startsWith(configDir, Qt::CaseInsensitive))
				offerImport = true;
		}
	}

	const bool locate = state.missing && !reference->writtenPath().isEmpty();
	readout.chooseButton->setText(locate ? QCoreApplication::translate("ConvolutionCardEditor", "Locate...") : QString());
	readout.chooseButton->setToolTip(locate
		? QCoreApplication::translate("ConvolutionCardEditor", "Locate the missing file")
		: QCoreApplication::translate("ConvolutionCardEditor", "Select impulse response file"));

	readout.shownState = state;
	readout.view->setState(state);
	readout.importButton->setVisible(offerImport);
	if (onShown)
		onShown();
	// The presence answer (audit #467 TD-59) describes the card again.
	if (state.checking)
	{
		reference->askNothing();
		reference->askPresence(readout.refresh);
	}
	else if (askAudioService)
		reference->askAudioService(state.fullPath, readout.filterTable->getConfigPath(),
			[&readout](const QString& problem) {
				if (problem.isEmpty())
					return;
				readout.shownState.statusText = problem;
				readout.shownState.statusSeverity = ReferenceCardState::Severity::Critical;
				readout.view->setState(readout.shownState);
				readout.importButton->setVisible(true);
			});
	else
		reference->askNothing();
}
