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

#include <memory>
#include <string>
#include <vector>

#include "dsp/IrRateConversion.h"
#include "services/security/ConfigFileReference.h"

// Decoded impulse-response PCM, shared between filters that reference the same
// IR file. Each live filter keeps a shared_ptr to its entry; the process-wide
// cache (IrCache.cpp) holds only weak references, so an entry survives exactly
// as long as some filter still uses it.
struct IrCacheEntry
{
	unsigned channels = 0;
	unsigned frames = 0;
	// Channel-major IR samples; each inner vector has `frames` elements.
	std::vector<std::vector<double>> buffers;
	IrConversionKind conversion = IrConversionKind::None;
	unsigned addedDelayFrames = 0;
	int sourceSampleRate = 0;

	std::wstring convertTo(double sampleRate, const JudgedPath& file);
};

// Checks dimensions declared by an impulse-response header without allocating
// its PCM. Empty means the dimensions fit; otherwise the returned sentence
// names the file and the refused size (audit #467 TD-57).
std::wstring validateIrSize(const JudgedPath& filename);
// The most samples (frames times channels) of one impulse response file the
// cache accepts. A program that writes such a file checks against this.
unsigned long long maximumIrSamples();

// Returns the common channel length after removing frames whose samples are at
// or below -140 dB relative to the IR peak. Leading silence is retained, and a
// non-empty all-zero IR retains one frame.
unsigned trailingSilenceTrimmedLength(
	const std::vector<std::vector<double>>& buffers, unsigned frames);

// Loads the impulse response at `filename` (or returns the cached copy, keyed
// by path + mtime + sample rate + silence-removal setting), validated against the device sample rate.
// A supported rate mismatch converts once on load, before silence removal.
// Returns nullptr and logs when the file is unreadable, the sample rate does
// not match and cannot convert, or the file has no usable audio (0 frames / 0 channels /
// frames > INT_MAX). One implementation shared by ConvolutionFilter and
// MultiConvolutionFilter so the intake hardening and the cache cannot
// diverge between them.
// When failureReason is provided, it receives the same reason as the log so
// filter setup can attach it to the owning config line (audit #566 TD-98).
std::shared_ptr<const IrCacheEntry> loadIrCached(
	const JudgedPath& filename, double sampleRate, bool ignoreTrailingSilence,
	std::wstring* failureReason = nullptr);
