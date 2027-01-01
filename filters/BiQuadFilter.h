/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2014  Jonas Thedering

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

#include "engine/IFilter.h"
#include "BiQuad.h"
#include <vector>
#include <string>

// Q factors of the 2nd-order sections of a Butterworth filter of the given
// order (poles are equally spaced on the unit circle; Q of a conjugate pole
// pair = -1/(2*cos(theta))). Spreading them over a cascade keeps Fc the -3 dB
// point of the whole filter, which a wall of identical sections would not.
// Shared with the subsonic cascade of LoudnessCorrection, whose orderless
// sections would otherwise sit 3 dB too high at the cutoff.
std::vector<double> butterworthSectionQs(unsigned order);

#pragma AVRT_VTABLES_BEGIN
class BiQuadFilter : public IFilter
{
public:
    // order is the cascade order (1..16; band-pass and notch are forced even
    // and at least 2, because those types are built from 2nd-order sections
    // only). qGiven says whether the line named a Q or bandwidth itself: a
    // cascade without one spreads Butterworth Q factors over its sections so
    // Fc stays the -3 dB point, while an explicit Q is used for every section
    // (ported from evoeram/equalizerAPO64).
    BiQuadFilter(BiQuad::Type type, double dbGain, double freq, double bandwidthOrQOrS, bool isBandwidthOrS, bool isCornerFreq, unsigned order = 2, bool qGiven = false);
    virtual ~BiQuadFilter() = default;

    unsigned getOrder() const { return order; }

    bool getInPlace() override { return true; }
    std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount, std::vector<std::wstring> channelNames) override;
    void process(double** output, double** input, unsigned frameCount) override;

private:
    BiQuad::Type type;
    double dbGain;
    double freq;
    double bandwidthOrQOrS;
    bool isBandwidthOrS;
    bool isCornerFreq;
    unsigned order;
    unsigned sectionCount;
    bool qGiven;

    size_t channelCount;

    // Coefficient and state vectors (using unaligned SIMD loads/stores).
    // Layout is section-major: section s owns the channelCount entries that
    // start at s * channelCount.
    std::vector<double> a0, a1, a2, b1, b2; // Coefficients
    std::vector<double> x1, x2, y1, y2;     // State variables

    // Processes a Highway-vector-width group of channels at a time (NEON on
    // ARM64, the widest enabled x86 target otherwise). Leftover channels that
    // do not fill a vector run in pairs through process_dual (two independent
    // dependency chains overlapped in one loop, scalar arithmetic identical to
    // process_scalar bit for bit); a final odd channel goes through
    // process_scalar. planBiQuadKernels decides the split. coefBase selects
    // the section's slice of the SoA vectors.
    bool skipSilentChannels(double** output, double** input, unsigned frameCount, unsigned startChannel, unsigned numChannels, size_t coefBase);
    void process_simd(double** output, double** input, unsigned frameCount, unsigned startChannel, unsigned numChannels, size_t coefBase);
    void process_dual(double** output, double** input, unsigned frameCount, unsigned startChannel, size_t coefBase);
    void process_scalar(double** output, double** input, unsigned frameCount, unsigned startChannel, size_t coefBase);
};
#pragma AVRT_VTABLES_END