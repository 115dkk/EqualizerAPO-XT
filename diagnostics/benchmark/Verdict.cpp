/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "diagnostics/benchmark/Verdict.h"

#include <algorithm>

namespace eapo::bench
{
size_t countBatchesOver(const std::vector<double>& batchSeconds, double limitSeconds)
{
	return static_cast<size_t>(std::count_if(batchSeconds.cbegin(), batchSeconds.cend(),
		[limitSeconds](double seconds) { return seconds > limitSeconds; }));
}

Verdict judge(const VerdictInput& input)
{
	Verdict verdict;
	verdict.dropouts = input.batchesOverLimit != 0;
	verdict.tight = !verdict.dropouts && input.limitSeconds > 0.0
		&& input.statistics.max > 0.8 * input.limitSeconds;
	verdict.clipping = input.output.samplesAboveFullScale != 0;
	return verdict;
}
}
