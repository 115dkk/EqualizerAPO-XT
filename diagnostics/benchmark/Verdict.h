/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>
#include <vector>

#include "diagnostics/benchmark/MeasurementRun.h"

namespace eapo::bench
{
// Counts batches that took longer than the audio carried by one buffer.
size_t countBatchesOver(const std::vector<double>& batchSeconds, double limitSeconds);

struct VerdictInput
{
	BatchStatistics statistics;
	size_t batchesOverLimit = 0;
	double limitSeconds = 0.0;
	OutputLevel output;
};

// Independent timing and output facts for a completed measurement.
struct Verdict
{
	bool dropouts = false;
	bool tight = false;
	bool clipping = false;
};

Verdict judge(const VerdictInput& input);
}
