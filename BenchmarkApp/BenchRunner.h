/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	Runs a measurement on a thread of its own and keeps what the window
	shows meanwhile. The measured thread only adds to a small locked record
	between buffers; the window reads it on a timer, so nothing is posted
	per buffer.
*/

#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

#include <QObject>
#include <QString>
#include <QVector>

#include "diagnostics/benchmark/ImpulseResponse.h"
#include "diagnostics/benchmark/MeasurementSession.h"

class QThread;

class BenchRunner : public QObject
{
	Q_OBJECT

public:
	// What a running session has measured so far.
	struct Live
	{
		bool measuring = false; // false: the configuration is still loading
		qint64 buffersDone = 0;
		qint64 buffersTotal = 0;
		qint64 buffersOver = 0;
		double busySeconds = 0.0;
		double slowestSeconds = 0.0;
		// The slowest buffer of each tenth of a second of audio, in ms.
		QVector<float> slotMs;
	};

	// What saving an impulse response came to.
	struct ResponseOutcome
	{
		bool stopped = false;
		bool saved = false;
		bool reachedLimit = false;
		// The file would hold more samples than Convolution reads.
		bool tooLong = false;
		bool diskFull = false;
		unsigned long long requiredBytes = 0;
		std::vector<eapo::bench::ConfigLineNote> skippedLines;
		QString error;
		QString includeName; // the file to Include
		QString wavPath;
		QString includePath;
	};

	explicit BenchRunner(QObject* parent = nullptr);
	~BenchRunner() override;

	bool busy() const;
	void startSession(const eapo::bench::SessionRequest& request);
	// Saves the impulse response to <wavPath> and a playback configuration
	// beside it. To avoid replacing unrelated files, name.wav uses the first
	// of name.txt, name (2).txt, name (3).txt, ... that is absent or has
	// identical contents.
	enum class SaveMode { ReplaceWav, NewFiles };
	void startResponse(const eapo::bench::ImpulseRequest& request, const QString& wavPath, SaveMode mode = SaveMode::ReplaceWav);
	// Asks the running job to end at the next buffer.
	void stop();
	// Also callable on the MCP reader thread when stdin closes.
	void beginShutdown();
	// Ends the running job and waits for it. For the window's close.
	void shutdown();

	Live live() const;
	double responseProgress() const;
	const eapo::bench::SessionResult& session() const { return sessionResult; }
	const ResponseOutcome& response() const { return responseOutcome; }

signals:
	void sessionFinished();
	void responseFinished();

private:
	void launch(std::function<void()> work, void (BenchRunner::* done)());
	void finishWorker(void (BenchRunner::* done)());

	std::mutex shutdownMutex;
	std::condition_variable shutdownChanged;
	bool closing = false;
	bool finished = false;
	QThread* worker = nullptr;
	std::atomic<bool> stopRequested{ false };
	std::atomic<double> responseFraction{ 0.0 };
	mutable std::mutex liveMutex;
	Live liveState;
	eapo::bench::SessionResult sessionResult;
	ResponseOutcome responseOutcome;
	std::thread shutdownWatch;
};
