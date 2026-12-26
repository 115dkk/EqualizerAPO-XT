/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"

#include "filters/dither/DitherKernels.h"

#include <algorithm>
#include <cmath>

namespace
{
std::uint32_t guardedSeed(std::uint32_t seed) noexcept
{
	return seed < 16386 ? seed + 16386 : seed;
}

std::uint32_t nextRandom(std::uint32_t& state) noexcept
{
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return state;
}

double uniform(std::uint32_t& state) noexcept
{
	return static_cast<double>(nextRandom(state)) * 0x1p-32;
}

double clampPcm(double sample, double scale) noexcept
{
	return (std::clamp)(sample, -1.0, (scale - 1.0) / scale);
}

// std::round, for values that fit a 64-bit integer. The library call costs
// more than the rest of the TPDF kernel.
double roundHalfAway(double value) noexcept
{
	const double whole = static_cast<double>(static_cast<std::int64_t>(value));
	const double rest = value - whole;
	return whole + static_cast<double>(rest >= 0.5) - static_cast<double>(rest <= -0.5);
}

double tpdfStep(std::uint32_t& randomState, double sample, double scale) noexcept
{
	// A NaN would pass the clamps unchanged. Twice full scale already ends at
	// the PCM limit whatever the dither adds, and it keeps the scaled value
	// inside roundHalfAway's range.
	if (!std::isfinite(sample))
		sample = 0.0;
	sample = (std::clamp)(sample, -2.0, 2.0);
	const double first = uniform(randomState);
	const double second = uniform(randomState);
	return clampPcm(roundHalfAway(sample * scale + first - second) / scale, scale);
}
}

namespace dither
{
TpdfDitherKernel::TpdfDitherKernel(unsigned depth, std::uint32_t seed) noexcept
	: initialSeed_(guardedSeed(seed)), scale_(std::ldexp(1.0, static_cast<int>(depth) - 1))
{
	reset();
}

void TpdfDitherKernel::reset() noexcept
{
	randomState_ = initialSeed_;
}

double TpdfDitherKernel::process(double sample) noexcept
{
	return tpdfStep(randomState_, sample, scale_);
}

void TpdfDitherKernel::process(double* output, const double* input,
	std::size_t frameCount) noexcept
{
	std::uint32_t randomState = randomState_;
	for (std::size_t frame = 0; frame < frameCount; ++frame)
		output[frame] = tpdfStep(randomState, input[frame], scale_);
	randomState_ = randomState;
}

NjadDitherKernel::NjadDitherKernel(unsigned depth, std::uint32_t seed) noexcept
	: seed_(guardedSeed(seed)), scale_(std::ldexp(1.0, static_cast<int>(depth) - 1))
{
	reset();
}

void NjadDitherKernel::reset() noexcept
{
	airwindows::reset(state_, seed_);
}

void NjadDitherKernel::resetErrorFeedback() noexcept
{
	airwindows::resetErrorFeedback(state_);
}

double NjadDitherKernel::process(double sample) noexcept
{
	return airwindows::process(state_, sample, scale_);
}

void NjadDitherKernel::process(double* output, const double* input,
	std::size_t frameCount) noexcept
{
	airwindows::process(state_, output, input, frameCount, scale_);
}

NaturalizeDitherKernel::NaturalizeDitherKernel(unsigned depth, std::uint32_t seed) noexcept
	: seed_(guardedSeed(seed)), scale_(std::ldexp(1.0, static_cast<int>(depth) - 1))
{
	reset();
}

void NaturalizeDitherKernel::reset() noexcept
{
	airwindows::reset(state_, seed_);
}

double NaturalizeDitherKernel::process(double sample) noexcept
{
	return airwindows::process(state_, sample, scale_);
}

void NaturalizeDitherKernel::process(double* output, const double* input,
	std::size_t frameCount) noexcept
{
	airwindows::process(state_, output, input, frameCount, scale_);
}
}
