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

#include "stdafx.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include "BiQuadFilter.h"
#include "BiQuadKernelPlan.h"
#include "diagnostics/performance/PerfProfile.h"
#include "dsp/SilentChannels.h"
#include "services/logging/Logging.h"

#include "hwy/highway.h"

namespace hn = hwy::HWY_NAMESPACE;

namespace
{
// First-order section (bilinear transform, prewarped at the corner
// frequency), a0-normalized. Odd-order low/high-pass and all-pass cascades
// start with one of these; their poles sit inside the unit circle for every
// t > 0, so no stability fallback is needed here.
void firstOrderCoefficients(BiQuad::Type type, double freq, double srate,
    double& out_b0, double& out_b1, double& out_b2, double& out_a1, double& out_a2)
{
    const double omega = 2.0 * std::numbers::pi * freq / srate;
    const double t = std::tan(omega / 2.0);
    const double d = 1.0 + t;
    out_b2 = 0.0;
    out_a2 = 0.0;
    if (type == BiQuad::LOW_PASS)
    {
        out_b0 = t / d;
        out_b1 = t / d;
        out_a1 = (t - 1.0) / d;
    }
    else if (type == BiQuad::HIGH_PASS)
    {
        out_b0 = 1.0 / d;
        out_b1 = -1.0 / d;
        out_a1 = (t - 1.0) / d;
    }
    else // ALL_PASS
    {
        out_b0 = (t - 1.0) / d;
        out_b1 = 1.0;
        out_a1 = (t - 1.0) / d;
    }
}
}

std::vector<double> butterworthSectionQs(unsigned order)
{
    std::vector<double> qs;
    const unsigned pairs = order / 2;
    qs.reserve(pairs);
    for (unsigned k = 1; k <= pairs; k++)
    {
        const double theta = std::numbers::pi * (2.0 * k + order - 1.0) / (2.0 * order);
        qs.push_back(-1.0 / (2.0 * std::cos(theta)));
    }
    return qs;
}

BiQuadFilter::BiQuadFilter(BiQuad::Type type, double dbGain, double freq, double bandwidthOrQOrS, bool isBandwidthOrS, bool isCornerFreq, unsigned order, bool qGiven)
    : type(type), dbGain(dbGain), freq(freq), bandwidthOrQOrS(bandwidthOrQOrS), isBandwidthOrS(isBandwidthOrS), isCornerFreq(isCornerFreq), order(order), sectionCount(1), qGiven(qGiven), channelCount(0)
{
    if (order < 1)
        order = 1;
    else if (order > 16)
        order = 16;
    // band-pass and notch are built from 2nd-order sections only, so their
    // order must be even
    if ((type == BiQuad::BAND_PASS || type == BiQuad::NOTCH) && (order & 1))
        order &= ~1u;
    if (order < 2 && (type == BiQuad::BAND_PASS || type == BiQuad::NOTCH))
        order = 2;
    // gain-type filters have no 1st-order section, so an odd order would
    // produce exactly the next even order's cascade; make that reading the
    // stored one (parse logs it, PR 708 review)
    if ((type == BiQuad::PEAKING || type == BiQuad::LOW_SHELF || type == BiQuad::HIGH_SHELF)
        && (order & 1))
        order += 1;
    this->order = order;

    sectionCount = (order + 1) / 2;
}

std::vector<std::wstring> BiQuadFilter::initialize(float sampleRate, unsigned maxFrameCount, std::vector<std::wstring> channelNames)
{
    this->channelCount = channelNames.size();

    const size_t total = (size_t)sectionCount * channelCount;
    a0.resize(total); a1.resize(total); a2.resize(total);
    b1.resize(total); b2.resize(total);
    x1.assign(total, 0.0); x2.assign(total, 0.0);
    y1.assign(total, 0.0); y2.assign(total, 0.0);

    // Per-stage gain for cascaded gain-type filters keeps the total gain at
    // dbGain (n sections at dbGain/n dB each stack to dbGain dB).
    double stageGain = dbGain;
    if (sectionCount > 1 && (type == BiQuad::PEAKING || type == BiQuad::LOW_SHELF || type == BiQuad::HIGH_SHELF))
        stageGain = dbGain / sectionCount;

    // Q distribution for multi-section cascades of the filter types that
    // actually have a Butterworth design: LP and HP only. A notch or
    // band-pass cascade with Butterworth section Q factors widens the band
    // far past what a single section of the same line shows (PR 708 review:
    // "ON NO Fc 1000 Hz Order 4" spanned 399-2490 Hz), so those types - and
    // the all-pass, whose cascade is a phase design - keep the line's own
    // width in every section.
    std::vector<double> sectionQs;
    bool useSectionQs = false;
    if (sectionCount > 1 && (type == BiQuad::LOW_PASS || type == BiQuad::HIGH_PASS))
    {
        if (isBandwidthOrS)
        {
            // bandwidth in octaves -> equivalent Q per section
            const double p2n = pow(2.0, bandwidthOrQOrS);
            sectionQs.assign(order / 2, sqrt(p2n) / (p2n - 1.0));
            useSectionQs = true;
        }
        else if (!qGiven)
        {
            // distribute Butterworth Q factors so that Fc stays the -3 dB point
            sectionQs = butterworthSectionQs(order);
            useSectionQs = true;
        }
    }

    for (unsigned section = 0; section < sectionCount; section++)
    {
        const size_t base = (size_t)section * channelCount;
        const bool isFirstOrder = (order & 1) && section == 0
            && (type == BiQuad::LOW_PASS || type == BiQuad::HIGH_PASS || type == BiQuad::ALL_PASS);

        if (isFirstOrder)
        {
            double b0, b1c, b2c, a1c, a2c;
            firstOrderCoefficients(type, freq, sampleRate, b0, b1c, b2c, a1c, a2c);
            // PR 708 review: above Nyquist the prewarped tangent leaves the
            // first quadrant, and exactly at Nyquist (t - 1) / (t + 1) rounds
            // to 1.0, putting the pole on the unit circle - an impulse made
            // the output grow without bound. The 2nd-order sections pass the
            // signal through in that case; the 1st-order section does the
            // same, so one bad line still cannot turn the channel into NaN.
            const bool stableFirstOrder = std::isfinite(b0) && std::isfinite(b1c)
                && std::isfinite(a1c) && std::abs(a1c) < 1.0;
            if (!stableFirstOrder)
            {
                LogF(L"Filter at %g Hz cannot be realised at a %g Hz sample rate (unstable or non-finite coefficients); passing the signal through",
                    freq, static_cast<double>(sampleRate));
                b0 = 1.0;
                b1c = b2c = a1c = a2c = 0.0;
            }
            for (unsigned i = 0; i < channelCount; i++)
            {
                a0[base + i] = b0;
                b1[base + i] = b1c;
                b2[base + i] = b2c;
                a1[base + i] = a1c;
                a2[base + i] = a2c;
            }
            continue;
        }

        double biquadFreq = freq;
        double stageQOrS = bandwidthOrQOrS;
        bool stageIsBandwidthOrS = isBandwidthOrS;

        if (useSectionQs)
        {
            // An odd-order cascade spent its first section on the 1st-order
            // stage, so the 2nd-order sections start one slot into the list.
            stageQOrS = sectionQs[section - ((order & 1) ? 1 : 0)];
            stageIsBandwidthOrS = false;
        }

        // The centre/corner conversion only applies when the line named a
        // corner frequency: an "LSC"/"HSC" line already gives the centre, and
        // shifting it again would retune the shelf.
        if (isCornerFreq && (type == BiQuad::LOW_SHELF || type == BiQuad::HIGH_SHELF))
        {
            double shelfS = stageQOrS;
            if (!stageIsBandwidthOrS) // Q
            {
                const double q = stageQOrS;
                const double a = pow(10, stageGain / 40);
                shelfS = 1.0 / ((1.0 / (q * q) - 2.0) / (a + 1.0 / a) + 1.0);
            }
            const double centerFreqFactor = pow(10.0, abs(stageGain) / 80.0 / shelfS);
            if (type == BiQuad::LOW_SHELF)
                biquadFreq *= centerFreqFactor;
            else
                biquadFreq /= centerFreqFactor;
        }

        // A single master BiQuad performs the coefficient calculation shared by
        // all channels.
        BiQuad masterBiquad(type, stageGain, biquadFreq, sampleRate, stageQOrS, stageIsBandwidthOrS);

        double temp_a0;
        double temp_coeffs[4];

        masterBiquad.getCoefficients(temp_coeffs, temp_a0);

        // Audit #348 TD-13: the parser rejects non-positive frequency, Q,
        // bandwidth and slope, but a frequency at or above Nyquist (a filter
        // written for 96 kHz on a 44.1 kHz device) still reaches the cookbook
        // formulas. Above Nyquist the design folds back and stays stable, which
        // is the long-standing behaviour and is kept; exactly at Nyquist, or with
        // any other degenerate input, the poles land on or outside the unit
        // circle and the output grows without bound. Such a section passes the
        // signal through instead, so one bad line cannot turn the channel into
        // NaN (the engine has no output guard).
        const bool finiteCoefficients = std::isfinite(temp_a0)
            && std::isfinite(temp_coeffs[0]) && std::isfinite(temp_coeffs[1])
            && std::isfinite(temp_coeffs[2]) && std::isfinite(temp_coeffs[3]);
        const bool stable = finiteCoefficients
            && std::abs(temp_coeffs[3]) < 1.0
            && std::abs(temp_coeffs[2]) < 1.0 + temp_coeffs[3];
        if (!stable)
        {
            LogF(L"Filter at %g Hz cannot be realised at a %g Hz sample rate (unstable or non-finite coefficients); passing the signal through",
                freq, static_cast<double>(sampleRate));
            temp_a0 = 1.0;
            temp_coeffs[0] = temp_coeffs[1] = temp_coeffs[2] = temp_coeffs[3] = 0.0;
        }
        else if (section == 0 && biquadFreq >= sampleRate / 2.0)
        {
            TraceF(L"Filter at %g Hz is at or above the Nyquist frequency of a %g Hz stream; its response folds back",
                biquadFreq, static_cast<double>(sampleRate));
        }

        // Populate the SoA vectors with the coefficients for all channels.
        // The mapping is based on the original `process` function's variable usage:
        // result = a0*sample + a[1]*x2 + a[0]*x1 - a[3]*y2 - a[2]*y1;
        // Textbook: result = b0*sample + b2*x2 + b1*x1 - a2*y2 - a1*y1
        const double coeff_b1 = temp_coeffs[0];
        const double coeff_b2 = temp_coeffs[1];
        const double coeff_a1 = temp_coeffs[2];
        const double coeff_a2 = temp_coeffs[3];

        for (unsigned i = 0; i < channelCount; ++i)
        {
            this->a0[base + i] = temp_a0;   // Corresponds to b0
            this->b1[base + i] = coeff_b1;  // Corresponds to b1
            this->b2[base + i] = coeff_b2;  // Corresponds to b2
            this->a1[base + i] = coeff_a1;  // Corresponds to a1
            this->a2[base + i] = coeff_a2;  // Corresponds to a2
        }
    }

    return channelNames;
}

#pragma AVRT_CODE_BEGIN

// Writes the zeros and returns true when the channels carry nothing. The groups
// of planBiQuadKernels stay as they are and are skipped whole: a channel moved
// to another kernel could round differently.
bool BiQuadFilter::skipSilentChannels(double** output, double** input, unsigned frameCount, unsigned startChannel, unsigned numChannels, size_t coefBase)
{
    for (unsigned i = startChannel; i < startChannel + numChannels; ++i)
    {
        if (!silence::isSkippable(input[i], frameCount)
            || x1[coefBase + i] != 0.0 || x2[coefBase + i] != 0.0
            || y1[coefBase + i] != 0.0 || y2[coefBase + i] != 0.0)
            return false;
    }
    for (unsigned i = startChannel; i < startChannel + numChannels; ++i)
        std::fill_n(output[i], frameCount, 0.0);
    return true;
}

void BiQuadFilter::process(double** output, double** input, unsigned frameCount)
{
	PerfScope _ps("BiQuadFilter::process");
	// FTZ/DAZ is enabled once at the engine boundary by MxcsrFtzDazGuard;
	// individual filters do not touch MXCSR.

    // Kernel split is decided by planBiQuadKernels; see BiQuadKernelPlan.h for
    // the contract. `width` is 8/4/2 on the x86 targets and 2 on ARM64 NEON.
    const hn::ScalableTag<double> d;
    const unsigned width = (unsigned)hn::Lanes(d);
    const BiQuadKernelPlan plan = planBiQuadKernels((unsigned)channelCount, width);

    // The sections cascade in place: section 0 reads the stream's input, every
    // later section reads what the previous one wrote into the output buffers
    // (the filter runs in-place, so those are the same storage).
    for (unsigned s = 0; s < sectionCount; ++s)
    {
        const size_t coefBase = (size_t)s * channelCount;
        double** sectionInput = (s == 0) ? input : output;

        if (plan.simdChannels > 0)
            process_simd(output, sectionInput, frameCount, 0, plan.simdChannels, coefBase);

        for (unsigned c = plan.simdChannels; c < plan.simdChannels + plan.pairedChannels; c += 2)
            process_dual(output, sectionInput, frameCount, c, coefBase);

        if (plan.singleChannels > 0)
            process_scalar(output, sectionInput, frameCount, plan.simdChannels + plan.pairedChannels, coefBase);
    }
}


// Processes Lanes(d) channels at a time. The biquad is stored as SoA across
// channels, so the per-frame input samples for the active channel group live in
// separate pointers (input[i+k][j]); Highway has no portable pointer-array
// gather, so we marshal them through a small stack buffer and likewise scatter
// the result. The FMA op order of the coefficient/state math is deliberate:
// reordering it changes per-target output (the SSE2 build, which has no FMA
// hardware, gets the same mul+add Highway emits).
void BiQuadFilter::process_simd(double** output, double** input, unsigned frameCount, unsigned startChannel, unsigned numChannels, size_t coefBase)
{
    const hn::ScalableTag<double> d;
    const size_t N = hn::Lanes(d);

    for (unsigned i = startChannel; i < startChannel + numChannels; i += (unsigned)N)
    {
        if (skipSilentChannels(output, input, frameCount, i, (unsigned)N, coefBase))
            continue;

        const auto _a0 = hn::LoadU(d, &a0[coefBase + i]);
        const auto _b1 = hn::LoadU(d, &b1[coefBase + i]);
        const auto _b2 = hn::LoadU(d, &b2[coefBase + i]);
        const auto _a1 = hn::LoadU(d, &a1[coefBase + i]);
        const auto _a2 = hn::LoadU(d, &a2[coefBase + i]);

        auto _x1 = hn::LoadU(d, &x1[coefBase + i]);
        auto _x2 = hn::LoadU(d, &x2[coefBase + i]);
        auto _y1 = hn::LoadU(d, &y1[coefBase + i]);
        auto _y2 = hn::LoadU(d, &y2[coefBase + i]);

        alignas(64) double gather[hn::MaxLanes(d)];
        alignas(64) double scatter[hn::MaxLanes(d)];

        for (unsigned j = 0; j < frameCount; ++j)
        {
            for (size_t k = 0; k < N; ++k)
                gather[k] = input[i + k][j];
            const auto _sample = hn::LoadU(d, gather);

            // result = a0*sample + b1*x1 + b2*x2 - a1*y1 - a2*y2
            auto result = hn::Mul(_a0, _sample);
            result = hn::MulAdd(_b1, _x1, result);
            result = hn::MulAdd(_b2, _x2, result);
            result = hn::NegMulAdd(_a1, _y1, result);
            result = hn::NegMulAdd(_a2, _y2, result);

            _x2 = _x1; _x1 = _sample;
            _y2 = _y1; _y1 = result;

            hn::StoreU(result, d, scatter);
            for (size_t k = 0; k < N; ++k)
                output[i + k][j] = scatter[k];
        }

        hn::StoreU(_x1, d, &x1[coefBase + i]);
        hn::StoreU(_x2, d, &x2[coefBase + i]);
        hn::StoreU(_y1, d, &y1[coefBase + i]);
        hn::StoreU(_y2, d, &y2[coefBase + i]);
    }
}


// Two leftover channels at a time: both loop-carried dependency chains live in
// registers and overlap in the pipeline, which roughly halves the
// latency-bound cost of running them back to back. The per-channel expression
// is textually identical to process_scalar, so this kernel produces the same
// bits as the single-chain kernel on every target; only the scheduling
// differs. BiQuadKernelTests pins that equality.
void BiQuadFilter::process_dual(double** output, double** input, unsigned frameCount, unsigned startChannel, size_t coefBase)
{
    if (skipSilentChannels(output, input, frameCount, startChannel, 2, coefBase))
        return;

    const unsigned chA = startChannel;
    const unsigned chB = startChannel + 1;

    double a_x1 = x1[coefBase + chA], a_x2 = x2[coefBase + chA], a_y1 = y1[coefBase + chA], a_y2 = y2[coefBase + chA];
    double b_x1v = x1[coefBase + chB], b_x2v = x2[coefBase + chB], b_y1 = y1[coefBase + chB], b_y2 = y2[coefBase + chB];
    const double a_c0 = a0[coefBase + chA], a_cb1 = b1[coefBase + chA], a_cb2 = b2[coefBase + chA], a_ca1 = a1[coefBase + chA], a_ca2 = a2[coefBase + chA];
    const double b_c0 = a0[coefBase + chB], b_cb1 = b1[coefBase + chB], b_cb2 = b2[coefBase + chB], b_ca1 = a1[coefBase + chB], b_ca2 = a2[coefBase + chB];
    const double* inputA = input[chA];
    const double* inputB = input[chB];
    double* outputA = output[chA];
    double* outputB = output[chB];

    for (unsigned j = 0; j < frameCount; ++j)
    {
        double sampleA = inputA[j];
        double sampleB = inputB[j];
        double resultA = a_c0 * sampleA + a_cb1 * a_x1 + a_cb2 * a_x2 - a_ca1 * a_y1 - a_ca2 * a_y2;
        double resultB = b_c0 * sampleB + b_cb1 * b_x1v + b_cb2 * b_x2v - b_ca1 * b_y1 - b_ca2 * b_y2;
        a_x2 = a_x1;
        a_x1 = sampleA;
        b_x2v = b_x1v;
        b_x1v = sampleB;
        a_y2 = a_y1;
        a_y1 = resultA;
        b_y2 = b_y1;
        b_y1 = resultB;
        outputA[j] = resultA;
        outputB[j] = resultB;
    }

    x1[coefBase + chA] = a_x1; x2[coefBase + chA] = a_x2; y1[coefBase + chA] = a_y1; y2[coefBase + chA] = a_y2;
    x1[coefBase + chB] = b_x1v; x2[coefBase + chB] = b_x2v; y1[coefBase + chB] = b_y1; y2[coefBase + chB] = b_y2;
}


// Scalar processing for any final leftover channels (e.g., the 7th channel in a 7.1 setup)
void BiQuadFilter::process_scalar(double** output, double** input, unsigned frameCount, unsigned startChannel, size_t coefBase)
{
    for (unsigned i = startChannel; i < channelCount; ++i)
    {
        if (skipSilentChannels(output, input, frameCount, i, 1, coefBase))
            continue;

        double cur_x1 = x1[coefBase + i], cur_x2 = x2[coefBase + i];
        double cur_y1 = y1[coefBase + i], cur_y2 = y2[coefBase + i];
        const double c_a0 = a0[coefBase + i], c_b1 = b1[coefBase + i], c_b2 = b2[coefBase + i];
        const double c_a1 = a1[coefBase + i], c_a2 = a2[coefBase + i];
        const double* inputChannel = input[i];
        double* outputChannel = output[i];
        for (unsigned j = 0; j < frameCount; ++j)
        {
            double sample = inputChannel[j];
            double result = c_a0 * sample + c_b1 * cur_x1 + c_b2 * cur_x2 - c_a1 * cur_y1 - c_a2 * cur_y2;
            cur_x2 = cur_x1;
            cur_x1 = sample;
            cur_y2 = cur_y1;
            cur_y1 = result;
            outputChannel[j] = result;
        }
        x1[coefBase + i] = cur_x1; x2[coefBase + i] = cur_x2;
        y1[coefBase + i] = cur_y1; y2[coefBase + i] = cur_y2;
    }
}
#pragma AVRT_CODE_END
