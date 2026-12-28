/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstddef>
#include <cstdint>

#include "filters/dither/AirwindowsDither.h"

namespace dither
{
class TpdfDitherKernel
{
public:
	TpdfDitherKernel(unsigned depth, std::uint32_t seed) noexcept;

	void reset() noexcept;
	double process(double sample) noexcept;
	void process(double* output, const double* input, std::size_t frameCount) noexcept;

private:
	std::uint32_t initialSeed_ = 0;
	std::uint32_t randomState_ = 0;
	double scale_ = 1.0;
};

class NjadDitherKernel
{
public:
	NjadDitherKernel(unsigned depth, std::uint32_t seed) noexcept;

	void reset() noexcept;
	void resetErrorFeedback() noexcept;
	double process(double sample) noexcept;
	void process(double* output, const double* input, std::size_t frameCount) noexcept;

private:
	std::uint32_t seed_ = 0;
	double scale_ = 1.0;
	airwindows::NjadState state_;
};

class NaturalizeDitherKernel
{
public:
	NaturalizeDitherKernel(unsigned depth, std::uint32_t seed) noexcept;

	void reset() noexcept;
	double process(double sample) noexcept;
	void process(double* output, const double* input, std::size_t frameCount) noexcept;

private:
	std::uint32_t seed_ = 0;
	double scale_ = 1.0;
	airwindows::NaturalizeState state_;
};
}
