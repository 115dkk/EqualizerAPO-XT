/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <engine/IFilter.h>
#include <filters/BiQuad.h>

#include <vector>

#pragma AVRT_VTABLES_BEGIN
class LinkwitzTransformFilter final : public IFilter
{
public:
	explicit LinkwitzTransformFilter(const struct LinkwitzTransformCommand& settings);

	bool getInPlace() override { return true; }
	std::vector<std::wstring> initialize(float sampleRate, unsigned maxFrameCount,
		std::vector<std::wstring> channelNames) override;
	void process(double** output, double** input, unsigned frameCount) override;

	// Computes the digital biquad coefficients (b0, b1, b2, a1, a2 in the
	// y[n] = b0*x[n] + b1*x[n-1] + b2*x[n-2] - a1*y[n-1] - a2*y[n-2] form).
	// Pure, so the tests can check the design without a filter instance.
	static void computeCoefficients(double sampleRate, double f0, double q0,
		double fp, double qp, double (&coefficients)[5]);

private:
	double f0, q0, fp, qp;
	std::vector<BiQuad> biQuads;
};
#pragma AVRT_VTABLES_END
