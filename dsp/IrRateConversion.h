/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

enum class IrConversionKind { None, Centred, MinimumPhase, Padded };

struct IrConversionVerdict
{
	IrConversionKind kind = IrConversionKind::None;
	unsigned addedDelayFrames = 0; // Device frames, nonzero only for Padded.
};

bool irRateConversionSupported(double sourceRate, double targetRate) noexcept;

// Decide once for the entire file without building the output channels.
IrConversionVerdict classifyIrRateConversion(
	const std::vector<std::vector<double>>& channels, unsigned frames,
	double sourceRate, double targetRate);

struct IrConversionResult
{
	IrConversionVerdict verdict;
	unsigned frames = 0;
	std::vector<std::vector<double>> channels;
};

// Check the caller's limit before allocating the converted channels. Keep
// the full length so the caller can report the refused size without guessing.
struct IrConversionTooLong : std::length_error
{
	explicit IrConversionTooLong(uint64_t length) : std::length_error("Converted IR is too long"), frames(length) {}
	uint64_t frames;
};

IrConversionResult convertIrRate(
	const std::vector<std::vector<double>>& channels, unsigned frames,
	double sourceRate, double targetRate, unsigned maxFrames = (std::numeric_limits<unsigned>::max)());
