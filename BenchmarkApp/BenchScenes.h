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

// A line of the configuration the engine had something to say about.
struct BenchLineNote
{
	QString file; // as the engine opened it
	int line = 0; // 1-based; 0 when the note is not about a line
	QString text; // the engine's reason
	QString statement; // the line itself, as the engine read it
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
// The file was read and a line of it refused to set up. rootName is the
// measured file's name: a line of another (included) file is named with its
// file.
DevicePanelState refused(const BenchLineNote& line, const QString& rootName);
// "4, 9" for lines of the measured file; "3 (room.txt)" for a line of another.
QString lineList(const QVector<BenchLineNote>& lines, const QString& rootName);
// Adds what the engine left out to a panel, under a rule: one sentence, then
// for each file its line numbers and the lines themselves. A panel that said
// all is well becomes a caution.
void noteSkipped(DevicePanelState& state, const QVector<BenchLineNote>& lines);
// True when noteSkipped has added to the panel.
bool namesSkipped(const DevicePanelState& state);
DevicePanelState responseTooLong();
// requiredBytes: what the save needs on the drive; 0 when unknown.
DevicePanelState responseDiskFull(quint64 requiredBytes);
DevicePanelState deviceMissing();

// inPlace: the files were saved where configurations are read from.
DevicePanelState responseSaved(const QString& includeName, bool inPlace, bool reachedLimit, double limitSeconds);
DevicePanelState recordSaved(const QString& fileName);
DevicePanelState saveFailed(const QString& systemText);
}
