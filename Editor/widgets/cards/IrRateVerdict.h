/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

/*
	What the convolution cards need to know about an impulse response the
	engine converts to the device rate when it loads it: which conversion the
	engine picks (classifyIrRateConversion) and, for the one kind that starts
	the response later, by how much. The answer needs the file's samples, so
	it is kept per file, file modification time and device rate; repainting a
	card or describing it again does not read the file again. No widgets and
	no threads here, so EditorLogicTests compiles it (docs/TestSeams.md).
*/

#pragma once

#include <functional>
#include <optional>

#include <QHash>
#include <QString>

#include "dsp/IrRateConversion.h"

namespace IrRateVerdict
{
// Up to this many samples (frames times channels) the card classifies on the
// UI thread; above it on the background file thread. The time goes into the
// transforms, whether or not the file is in the system's cache: a mono file
// this long took 10 ms, one twice as long 21 ms, which is more than a 16 ms
// frame (audit #711 TD-214).
inline constexpr qint64 kForegroundSampleLimit = 16384;
// Above either limit the card does not read the samples at all and shows
// the two rates without the added time: the classification holds every
// sample as a double and transforms eight times the frame count per channel.
inline constexpr qint64 kMaxSamples = qint64{1} << 24;
inline constexpr qint64 kMaxFrames = qint64{1} << 21;

// Whether the card reads the samples of a file of this shape.
bool readsSamples(qint64 frames, int channels);

// The time a Padded conversion adds, in milliseconds with two decimals
// ("2.42"); empty for every other kind and without a device rate.
QString addedMilliseconds(const IrConversionVerdict& verdict, unsigned deviceRate);

// Reads every sample of path as the engine does (libsndfile, as doubles) and
// returns the conversion the engine picks for deviceRate. Nothing when the
// file cannot be read in full or the classification fails. Blocks for the
// file read and the transforms; any thread.
std::optional<IrConversionVerdict> classifyFile(const QString& path, unsigned deviceRate);

// The verdicts already known, and who waits for a classification running
// off the UI thread. Used on the UI thread only.
class Cache
{
public:
	static QString keyFor(const QString& path, qint64 modifiedMs, unsigned deviceRate);
	// The verdict for key, or null when it is not known yet.
	const IrConversionVerdict* find(const QString& key) const;
	void store(const QString& key, const IrConversionVerdict& verdict);
	// Registers answered to run once the classification for key ends; an
	// owner (a card) that asks again replaces its earlier request. True when
	// the classification must start, false while one for key already runs.
	bool wait(const QString& key, const void* owner, std::function<void()> answered);
	// The background classification for key ended: keeps the verdict, then
	// runs every request waiting for it, once.
	void finish(const QString& key, const IrConversionVerdict& verdict);

	// The one cache every card shares.
	static Cache& shared();

private:
	QHash<QString, IrConversionVerdict> verdicts;
	QHash<QString, QHash<const void*, std::function<void()>>> waiting;
};
}
