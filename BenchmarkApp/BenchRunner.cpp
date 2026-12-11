/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "BenchRunner.h"

#include <QDeadlineTimer>
#include <QFile>
#include <QFileInfo>
#include <QThread>

#include "audio/ChannelLayout.h"
#include "Editor/helpers/PluginUiThreadBridge.h"

using namespace eapo::bench;

namespace
{
// Whether text is what startResponse wrote for wavName: its first line plays
// that file.
bool isResponseLines(const QByteArray& text, const QString& wavName)
{
	const QString content = QString::fromUtf8(text);
	return (content.startsWith(QStringLiteral("Convolution: ")) || content.startsWith(QStringLiteral("Copy: EAPOXTIR_I1_O1=")))
		&& content.contains(wavName);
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

void BenchRunner::startResponse(const ImpulseRequest& request, const QString& wavPath)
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
	launch([this, job, wavPath]() {
		ResponseOutcome outcome;
		const ImpulseResult result = measureImpulseResponse(job);
		if (result.stopped)
			outcome.stopped = true;
		else if (!result.loaded)
			outcome.error = QString::fromStdWString(result.loadError);
		else
		{
			const QFileInfo wavInfo(wavPath);
			std::wstring error;
			bool written = false;
			if (result.mixesChannels)
			{
				written = writeFloatWav(wavPath.toStdWString(), result.matrix.data(), result.frames,
					result.inputChannels * result.outputChannels, result.sampleRate, error);
			}
			else
			{
				const std::vector<float> straight = straightResponse(result);
				written = writeFloatWav(wavPath.toStdWString(), straight.data(), result.frames, result.outputChannels,
					result.sampleRate, error);
			}
			if (!written)
				outcome.error = QString::fromStdWString(error);
			else
			{
				const std::vector<std::wstring> names = ChannelLayout::getChannelNames(
					static_cast<int>(job.setup.inputChannelCount), static_cast<int>(job.setup.channelMask));
				const std::wstring lines = reproductionLines(result, wavInfo.fileName().toStdWString(), names);
				const QByteArray text = QString::fromStdWString(lines).toUtf8() + "\r\n";
				// The person chose the WAV's name; the file beside it was not
				// asked about. It replaces only a file this app wrote for the
				// same WAV before, never another configuration (config.wav
				// next to config.txt).
				QString linesPath;
				for (int number = 1; linesPath.isEmpty(); number++)
				{
					const QString candidate = wavInfo.absolutePath() + QLatin1Char('/') + wavInfo.completeBaseName()
						+ (number == 1 ? QString() : QStringLiteral(" (%1)").arg(number)) + QStringLiteral(".txt");
					QFile existing(candidate);
					if (!existing.exists() || (existing.open(QIODevice::ReadOnly) && isResponseLines(existing.readAll(), wavInfo.fileName())))
						linesPath = candidate;
				}
				QFile file(linesPath);
				if (lines.empty() || !file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(text) != text.size())
					outcome.error = lines.empty() ? QStringLiteral("No lines play this response") : file.errorString();
				else
				{
					outcome.saved = true;
					outcome.reachedLimit = result.reachedLimit;
					outcome.includeName = QFileInfo(linesPath).fileName();
				}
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
