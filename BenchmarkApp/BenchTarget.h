/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	What the benchmark measures: a configuration file and the device it will
	play on. The Editor hands both over on the command line; started alone,
	the app takes the installed configuration and the default playback
	device.
*/

#pragma once

#include <QString>
#include <QVector>

#include "diagnostics/benchmark/ImpulseResponse.h"
#include "diagnostics/benchmark/MeasurementRecord.h"

struct BenchDeviceEntry
{
	QString guid;
	QString name;
	QString connection;
	QString kind;
	bool capture = false;
	bool isDefault = false;
	bool installed = false;
};

struct BenchTarget
{
	// False: the device named on the command line is not on this machine.
	bool deviceFound = false;
	bool asio = false;
	QString configPath;
	QString configName;
	QString deviceKind; // for the record: "endpoint", "asio", "voicemeeter"
	// Sample rate, channels, mask, names and the configuration path are
	// filled; maxFrameCount is the session's to set.
	EngineSetup setup{EngineHost::Benchmark};
	// The buffer the device works with: an endpoint's period, the buffer the
	// application chose on an ASIO entry. 0 when nothing reports one.
	unsigned deviceBufferFrames = 0;
	// What is measured when the device reports no buffer: 10 ms.
	unsigned fallbackBufferFrames = 480;

	// What an ASIO entry is measured with when no application has recorded a
	// buffer for it yet: a size applications commonly pick.
	static constexpr unsigned asioFallbackBufferFrames = 512;

	// The buffer a measurement uses when nobody chose one: the device's own,
	// else 512 samples on an ASIO entry and 10 ms elsewhere. The window and
	// the MCP server both start from it.
	unsigned defaultBufferFrames() const
	{
		if (deviceBufferFrames != 0)
			return deviceBufferFrames;
		return asio ? asioFallbackBufferFrames : fallbackBufferFrames;
	}

	// configPath and deviceGuid as given on the command line; either may be
	// empty. capture picks the recording side: the playback and the
	// recording entry of one ASIO driver carry the same identifier.
	static BenchTarget resolve(const QString& configPath, const QString& deviceGuid, bool capture);
	// The devices resolve() can find again by their GUID. A Voicemeeter strip
	// has no identifier, so it is not listed.
	static QVector<BenchDeviceEntry> devices();
	// A device that is on no machine: by default 48 kHz stereo in 10 ms buffers.
	// For checks on a machine without an audio device; the window never uses it.
	static BenchTarget standIn(const QString& configPath, unsigned sampleRate = 48000, unsigned channels = 2,
		unsigned bufferFrames = 480);

	eapo::bench::SessionRequest sessionRequest(unsigned frames, double seconds) const;
	eapo::bench::ImpulseRequest impulseRequest(unsigned frames, double maxSeconds) const;
	eapo::bench::RecordSubject recordSubject(unsigned frames, double seconds, const QString& measuredAtUtc) const;
};
