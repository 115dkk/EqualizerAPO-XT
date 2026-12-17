/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchRunner.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>

#include <windows.h>

#include "audio/ChannelLayout.h"
#include "Editor/helpers/PluginUiThreadBridge.h"
#include "platform/windows/Win32Error.h"

using namespace eapo::bench;

namespace
{
QString numberedPath(const QFileInfo& wav, int number, const QString& extension)
{
	return wav.absolutePath() + QLatin1Char('/') + wav.completeBaseName()
		+ (number == 1 ? QString() : QStringLiteral(" (%1)").arg(number)) + extension;
}

ImpulseSaveResult saveNewResponse(const ImpulseRequest& job, QString& wavPath)
{
	// The renderer replaces its destination. Stage beside the requested file
	// and publish without replacement, even if another client saves the same
	// name during rendering (audit #669 TD-158).
	const QFileInfo requested(wavPath);
	QTemporaryDir stage(requested.absoluteDir().filePath(QStringLiteral(".response-XXXXXX")));
	ImpulseSaveResult result;
	if (!stage.isValid())
	{
		result.writeError = stage.errorString().toStdWString();
		return result;
	}
	const auto rendered = QDir::toNativeSeparators(stage.filePath(QStringLiteral("response.wav"))).toStdWString();
	result = saveImpulseResponse(job, rendered);
	if (!result.saved)
		return result;
	for (int number = 1; ; number++)
	{
		const QString candidate = QDir::toNativeSeparators(numberedPath(requested, number, QStringLiteral(".") + requested.suffix()));
		if (MoveFileExW(rendered.c_str(), candidate.toStdWString().c_str(), 0))
		{
			wavPath = candidate;
			return result;
		}
		const DWORD error = GetLastError();
		if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS)
		{
			result.saved = false;
			result.writeError = win32::errorMessage(static_cast<long>(error));
			return result;
		}
	}
}
}

BenchRunner::BenchRunner(QObject* parent)
	: QObject(parent)
{
}

BenchRunner::~BenchRunner()
{
	shutdown();
}

bool BenchRunner::busy() const
{
	return worker != nullptr;
}

void BenchRunner::launch(std::function<void()> work, void (BenchRunner::* done)())
{
	if (worker != nullptr)
		return;
	stopRequested.store(false);
	worker = QThread::create(std::move(work));
	connect(worker, &QThread::finished, this, [this, done]() {
		// A plug-in's teardown may still be waiting for the window's thread to serve
		// it, so the wait keeps serving.
		PluginUiThreadBridge::waitServicing(*worker, QDeadlineTimer(QDeadlineTimer::Forever));
		worker->deleteLater();
		worker = nullptr;
		(this->*done)();
	});
	worker->start(QThread::HighPriority);
}

void BenchRunner::startSession(const SessionRequest& request)
{
	if (worker != nullptr)
		return;
	{
		std::lock_guard<std::mutex> lock(liveMutex);
		liveState = Live();
	}
	sessionResult = SessionResult();
	SessionRequest job = request;
	const double sampleRate = request.setup.sampleRate;
	const unsigned bufferFrames = request.bufferFrames;
	const double limitSeconds = sampleRate > 0.0 ? bufferFrames / sampleRate : 0.0;
	job.progress = [this, limitSeconds](const SessionProgress& progress) {
		if (progress.stage == SessionProgress::Stage::Measuring)
		{
			std::lock_guard<std::mutex> lock(liveMutex);
			liveState.measuring = true;
			liveState.buffersDone = qint64(progress.batchesDone);
			liveState.buffersTotal = qint64(progress.batchesTotal);
			liveState.busySeconds += progress.lastBatchSeconds;
			liveState.slowestSeconds = qMax(liveState.slowestSeconds, progress.lastBatchSeconds);
			if (progress.lastBatchSeconds > limitSeconds)
				liveState.buffersOver++;
			// The buffer that just ended is number batchesDone - 1.
			const double startSeconds = double(progress.batchesDone > 0 ? progress.batchesDone - 1 : 0) * limitSeconds;
			const int slot = int(startSeconds * 10.0);
			const float ms = float(progress.lastBatchSeconds * 1000.0);
			if (slot < liveState.slotMs.size())
				liveState.slotMs[slot] = qMax(liveState.slotMs[slot], ms);
			else
			{
				// A buffer longer than a slot leaves slots without one of
				// their own: they show the buffer they fall inside.
				while (liveState.slotMs.size() <= slot)
					liveState.slotMs.append(ms);
			}
		}
		return !stopRequested.load(std::memory_order_relaxed);
	};
	launch([this, job]() { sessionResult = runSession(job); }, &BenchRunner::sessionFinished);
}

void BenchRunner::startResponse(const ImpulseRequest& request, const QString& wavPath, SaveMode mode)
{
	if (worker != nullptr)
		return;
	responseOutcome = ResponseOutcome();
	responseFraction.store(0.0);
	ImpulseRequest job = request;
	job.progress = [this](double fraction) {
		responseFraction.store(fraction, std::memory_order_relaxed);
		return !stopRequested.load(std::memory_order_relaxed);
	};
	launch([this, job, wavPath, mode]() {
		ResponseOutcome outcome;
		outcome.wavPath = wavPath;
		const ImpulseSaveResult result = mode == SaveMode::NewFiles
			? saveNewResponse(job, outcome.wavPath) : saveImpulseResponse(job, wavPath.toStdWString());
		if (result.stopped)
			outcome.stopped = true;
		else if (result.tooLong)
			outcome.tooLong = true;
		else if (result.diskFull)
		{
			outcome.diskFull = true;
			outcome.requiredBytes = result.requiredBytes;
		}
		else if (!result.writeError.empty())
			outcome.error = QString::fromStdWString(result.writeError);
		else if (!result.loaded)
			outcome.error = QString::fromStdWString(result.loadError);
		else if (result.saved)
		{
			outcome.skippedLines = result.skippedLines;
			const QFileInfo wavInfo(outcome.wavPath);
			const std::vector<std::wstring> names = ChannelLayout::getChannelNames(
				static_cast<int>(job.setup.inputChannelCount), static_cast<int>(job.setup.channelMask));
			const std::wstring lines = reproductionLines(result, wavInfo.fileName().toStdWString(), names);
			const QByteArray text = QString::fromStdWString(lines).toUtf8() + "\r\n";
			// The person chose the WAV's name; the file beside it was not
			// asked about, so it never replaces a file that is there
			// (config.wav next to config.txt). A file that already holds
			// exactly these lines is kept; otherwise the name gets a number.
			for (int number = 1; ; number++)
			{
				if (lines.empty())
				{
					outcome.error = QStringLiteral("No lines play this response");
					break;
				}
				const QString candidate = numberedPath(wavInfo, number, QStringLiteral(".txt"));
				if (mode == SaveMode::ReplaceWav)
				{
					QFile existing(candidate);
					if (existing.exists() && (!existing.open(QIODevice::ReadOnly) || existing.readAll() != text))
						continue;
				}
				QFile file(candidate);
				if (!file.open(QIODevice::WriteOnly | (mode == SaveMode::NewFiles ? QIODevice::NewOnly : QIODevice::Truncate)))
				{
					if (mode == SaveMode::NewFiles && file.exists())
						continue;
					outcome.error = file.errorString();
				}
				else if (file.write(text) != text.size() || (mode == SaveMode::NewFiles && !file.flush()))
					outcome.error = file.errorString();
				else
				{
					outcome.saved = true;
					outcome.reachedLimit = result.reachedLimit;
					outcome.includeName = QFileInfo(candidate).fileName();
					outcome.includePath = QDir::toNativeSeparators(candidate);
				}
				break;
			}
		}
		responseOutcome = outcome;
	}, &BenchRunner::responseFinished);
}

void BenchRunner::stop()
{
	stopRequested.store(true);
}

void BenchRunner::shutdown()
{
	if (worker == nullptr)
		return;
	stopRequested.store(true);
	disconnect(worker, nullptr, this, nullptr);
	PluginUiThreadBridge::waitServicing(*worker, QDeadlineTimer(QDeadlineTimer::Forever));
	delete worker;
	worker = nullptr;
}

BenchRunner::Live BenchRunner::live() const
{
	std::lock_guard<std::mutex> lock(liveMutex);
	return liveState;
}

double BenchRunner::responseProgress() const
{
	return responseFraction.load(std::memory_order_relaxed);
}
