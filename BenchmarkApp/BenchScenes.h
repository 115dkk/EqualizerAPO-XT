/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	The words and figures of the benchmark window, built from numbers. A real
	measurement and the canned scenes of the shots both go through here, so
	the review material shows the sentences the app says.
*/

#pragma once

#include <QString>
#include <QVector>

#include "BenchModel.h"

// What a run measured, in the units the window shows.
struct BenchFigures
{
	double limitMs = 10.0;        // the time one buffer may take
	double seconds = 30.0;        // the length asked for
	double measuredSeconds = 0.0; // the audio measured so far
	qint64 buffers = 0;
	qint64 buffersOver = 0;
	double meanMs = 0.0;
	double slowestMs = 0.0;
	double cpuPercent = 0.0;
	// Known only once the run has ended.
	bool ended = false;
	double memoryMb = 0.0;
	unsigned delaySamples = 0;
	double sampleRate = 48000.0;
	bool hasPeak = false;
	double peakDb = 0.0;
	qint64 clipped = 0;
	// The device is an ASIO entry: the application chooses the buffer size.
	bool asio = false;
};

namespace BenchScenes
{
QString number(double value, int decimals = 1);
QString count(qint64 value);
// A limit as it is written in a sentence: "10", "2.7".
QString limitText(double limitMs);

BenchSubject subject(const QString& config, const QString& connection, const QString& device, unsigned sampleRate,
	unsigned channels, unsigned bufferFrames);
BenchChartState chart(const QVector<float>& slotMs, bool running, double limitMs, double seconds);
QVector<BenchReadout> readouts(const BenchFigures& figures);

QString loadingText();
QString progressText(double doneSeconds, double seconds);
QString responseProgressText(double fraction);

DevicePanelState verdict(const BenchFigures& figures, bool dropouts, bool tight, bool clipping);
DevicePanelState stopped(const BenchFigures& figures);
// The file itself cannot be read (unsaved, moved, locked).
DevicePanelState unreadable(const QString& systemText);
// The file was read and a line of it refused to set up.
DevicePanelState refused(const QString& systemText);
DevicePanelState deviceMissing();

// inPlace: the files were saved where configurations are read from.
DevicePanelState responseSaved(const QString& includeName, bool inPlace, bool reachedLimit, double limitSeconds);
DevicePanelState recordSaved(const QString& fileName);
DevicePanelState saveFailed(const QString& systemText);
}
