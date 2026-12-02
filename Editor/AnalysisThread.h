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

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include <QThread>
#include <QMutex>
#include <QMutexLocker>
#include <QWaitCondition>
#include <fftw3.h>

#include "engine/ConfigLoadTrace.h"
#include "devices/AbstractAPOInfo.h"
#ifdef _WIN32
// Windows sources that include this header still expect the device type to
// arrive with it, as it did before the header became portable.
#include "devices/DeviceAPOInfo.h"
#endif
#include "Editor/analysis/AnalysisRequestFence.h"
#include "Editor/analysis/AnalysisResponse.h"
#include "dsp/FftwRAII.h"

class FilterEngine;
class ImpulseMeasurement;
class QElapsedTimer;

class AnalysisThread : public QThread
{
	Q_OBJECT

public:
	class ResultLock
	{
	public:
		ResultLock(const ResultLock&) = delete;
		ResultLock& operator=(const ResultLock&) = delete;

		// The run's complex response. Never null, so callers do not have to
		// check before the first analysis has finished; an unfinished or
		// failed run yields an empty one. Taking a copy of the shared_ptr is
		// how the UI gets a snapshot: it costs a refcount rather than half a
		// megabyte, and it lets the lock go before any curve is built, because
		// the object it points at is never modified once published.
		std::shared_ptr<const AnalysisResponse> response() const;
		double peakGain() const;
		double initializationTime() const;
		double processingTime() const;
		unsigned processedFrames() const;
		const QString& errorText() const;
		const std::vector<ConfigLoadTraceEntry>& loadTrace() const;

	private:
		friend class AnalysisThread;
		explicit ResultLock(AnalysisThread& owner);

		AnalysisThread& owner;
		QMutexLocker<QMutex> locker;
	};

	// Keep plug-in work independent of the FFT response length: a delayed
	// impulse then needs only enough fixed blocks to fill that response. 16384
	// was the fastest of the measured 4096, 16384 and 65536 frame sizes.
	static constexpr int kAnalysisBlockFrames = 16384;

	AnalysisThread();
	~AnalysisThread();
	void setParameters(std::shared_ptr<AbstractAPOInfo> device, int channelMask, int channelIndex, const QString& configPath, int frameCount);
	ResultLock lockResult();

signals:
	void analysisFinished();

protected:
	void run() override;

private:
	// One request as run() takes it out of the input fields under the mutex.
	struct PendingRequest
	{
		std::shared_ptr<AbstractAPOInfo> device;
		int channelMask = 0;
		int channelIndex = 0;
		QString configPath;
		int frameCount = 0;
		AnalysisRequestFence::Ticket ticket = 0;
	};

	// run()'s phases (audit #467 TD-38). Each one that touches the shared
	// fields takes the mutex itself, for exactly the span run() used to hold
	// it; no lock is held across a call between them.
	// Waits for a request and takes it; false once quit is set.
	bool waitForRequest(PendingRequest& request);
	// The analysis itself, run inside AnalysisWorkerRecovery. Returns early,
	// publishing nothing, when quit is set or the request went stale.
	void analyseRequest(PendingRequest& request, bool& resultPublished);
	void prepareBuffers(int frameCount, int blockFrames, unsigned channelCount);
	// Feeds the impulse block by block; false if quit or a newer request
	// stopped it.
	bool measureImpulse(FilterEngine& engine, ImpulseMeasurement& measurement,
		AnalysisRequestFence::Ticket ticket, const QElapsedTimer& timer, unsigned sampleRate, int blockFrames,
		unsigned channelCount, double& processingTime, unsigned& processedFrames);
	std::shared_ptr<AnalysisResponse> buildResponse(const FilterEngine& engine,
		const ImpulseMeasurement& measurement, unsigned sampleRate, int frameCount, double& peakGain);
	// False if a newer request superseded this one.
	bool publishResult(AnalysisRequestFence::Ticket ticket, std::shared_ptr<AnalysisResponse>& response,
		double peakGain, double initializationTime, double processingTime, unsigned processedFrames,
		std::vector<ConfigLoadTraceEntry>& loadTrace, bool& resultPublished);
	void publishFailure(AnalysisRequestFence::Ticket ticket, const char* error, bool& resultPublished);
	// Whether the published result is still the current request's, so
	// analysisFinished may be emitted.
	bool confirmFinished(AnalysisRequestFence::Ticket ticket);

	QMutex mutex;
	QWaitCondition condition;
	std::atomic<bool> quit{false};
	AnalysisRequestFence requestFence;

	// input
	AnalysisRequestFence::Ticket requestTicket = 0;
	std::shared_ptr<AbstractAPOInfo> device;
	int channelMask = 0;
	int channelIndex = 0;
	QString configPath;
	int frameCount = 0;

	// output
	std::shared_ptr<const AnalysisResponse> resultResponse = std::make_shared<AnalysisResponse>();
	double peakGain = 0.0;
	double initializationTime = 0.0;
	double processingTime = 0.0;
	int processedFrames = 0;
	QString resultErrorText;
	std::vector<ConfigLoadTraceEntry> resultLoadTrace;

	// internal (not protected by mutex)
	int lastResponseFrames = -1;
	int lastBlockFrames = -1;
	int lastChannelCount = -1;
	std::vector<double> buf;
	std::vector<double> buf2;
	fftw::RealBuffer timeData;
	fftw::ComplexBuffer freqData;
	fftw::Plan planForward;
};
