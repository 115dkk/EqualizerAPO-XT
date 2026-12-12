/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	What the benchmark window shows, as plain data. The window fills these
	from a measurement (BenchFixtures fills them for the shots); the skin
	painters draw them and decide nothing.
*/

#pragma once

#include <QCoreApplication>
#include <QString>
#include <QVector>

#include "DeviceSelector/skins/DeviceSkinPainter.h"

// The translation context of every sentence in the window.
class Bench
{
	Q_DECLARE_TR_FUNCTIONS(Bench)
};

// What is measured: the configuration and the device the Editor handed over.
struct BenchSubject
{
	QString config;     // "config.txt"
	QString connection; // "Speakers"
	QString device;     // "USB Audio DAC"
	QString facts;      // "48000 Hz, 2 channels, buffers of 480 samples (10 ms)"

	// False when the device to measure on was not found: the strip then
	// shows the configuration alone, with no mark for a device.
	bool hasDevice() const
	{
		return !connection.isEmpty() || !device.isEmpty();
	}
};

// One number the measurement produced.
struct BenchReadout
{
	QString label;  // "Slowest processing time"
	QString value;  // "1.9"
	QString unit;   // "ms"
	QString extra;  // a second figure shown with the value: "512 samples"
};

// The time each buffer took over the run, one value per slot (the slowest
// buffer of that tenth of a second).
struct BenchChartState
{
	QVector<float> slotMs;
	int slotCount = 300;      // slots of the whole run; slotMs holds the measured ones
	double budgetMs = 10.0;   // the time a buffer may take
	double seconds = 30.0;    // length of the whole run
	bool running = false;     // slotMs is still growing
	QString caption;          // "Time per buffer"
	QString limitLabel;       // "limit 10 ms"
	QString unitLabel;        // "ms"
	QString secondsLabel;     // "s"
	double hover = 0.0;       // pointer over the chart, animated 0..1
};

struct BenchScene
{
	enum class Stage
	{
		Idle,
		Loading, // the configuration is being read; nothing is measured yet
		Running,
		Done,
		Failed // the configuration did not load: nothing was measured
	};

	Stage stage = Stage::Idle;
	BenchSubject subject;
	DevicePanelState verdict; // empty title: no panel
	double progress = 0.0;    // while Running: the part of the run that is done, 0..1
	QString progressText;     // "43% (13 s : 30 s)"
	BenchChartState chart;
	QVector<BenchReadout> readouts;
	// An impulse response is being measured for saving: the progress shows
	// over the last measurement.
	bool saving = false;
	// A whole run was measured, so there is a record to save.
	bool recordable = false;
	// What the last save came to. Empty title: no panel.
	DevicePanelState notice;
	// The device was not found: the button looks for it again.
	bool reconnect = false;
};
