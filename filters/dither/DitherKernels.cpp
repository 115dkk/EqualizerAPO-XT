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
	return std::ldexp(static_cast<double>(nextRandom(state)), -32);
}

double clampPcm(double sample, double scale) noexcept
{
	return (std::clamp)(sample, -1.0, (scale - 1.0) / scale);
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
	// A NaN would pass the clamp below unchanged; infinity clamps on its own.
	if (!std::isfinite(sample))
		sample = 0.0;
	const double quantized = std::round(sample * scale_
		+ uniform(randomState_) - uniform(randomState_)) / scale_;
	return clampPcm(quantized, scale_);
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
}
