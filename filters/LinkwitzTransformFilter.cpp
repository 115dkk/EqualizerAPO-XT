/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "stdafx.h"
#include "filters/LinkwitzTransformFilter.h"

#include "filters/LinkwitzTransformCommand.h"
#include "services/logging/Logging.h"

#include <algorithm>
#include <cmath>
#include <numbers>

LinkwitzTransformFilter::LinkwitzTransformFilter(const LinkwitzTransformCommand& settings)
	: f0(settings.f0), q0(settings.q0), fp(settings.fp), qp(settings.qp)
{
}

void LinkwitzTransformFilter::computeCoefficients(double sampleRate, double f0, double q0,
	double fp, double qp, double (&coefficients)[5])
{
	// Second-order Linkwitz transform, equalizing the response of a source
	// system (f0, Q0, e.g. driver in a closed box) to that of a target system
	// (fp, Qp):
	// H(s) = Gp(s) / G0(s) = (f0/fp)^2 * (s^2/w0^2 + s/(w0*Q0) + 1) / (s^2/wp^2 + s/(wp*Qp) + 1)
	// transformed to the digital domain via the bilinear transform with
	// pre-warping at f0 so that the source alignment is matched exactly.
	// The asymptotic low frequency gain is 20*log10((f0/fp)^2) = 40*log10(f0/fp) dB.
	//
	// Pre-warping is only valid for f0 below Nyquist: at f0 = srate/2 the warped
	// denominator degenerates to a double pole at z = -1 (drifting output), above
	// it c becomes negative and stable analog poles map outside the unit circle
	// (exponentially growing output). Clamp f0 to just below Nyquist so a shared
	// preset with an out-of-range f0 degrades gracefully instead of exploding
	// (ported from evoeram/equalizerAPO64 5fcd099f).
	const double f0Limited = (std::min)(f0, 0.999 * sampleRate / 2.0);
	if (f0Limited < f0)
		LogFStatic(L"Linkwitz transform: f0 %g Hz is at or above Nyquist (%g Hz), clamping to %g Hz",
			f0, sampleRate / 2.0, f0Limited);

	const double c = 1.0 / std::tan(std::numbers::pi_v<double> * f0Limited / sampleRate);
	const double scale = (f0Limited / fp) * (f0Limited / fp);
	const double A = scale; // (f0/fp)^2, factor of the target's w^2 term
	const double B = f0Limited / (fp * qp); // (f0/fp)/Qp, factor of the target's w term

	// numerator: source system (scaled), denominator: target system
	const double n0 = scale * (c * c + c / q0 + 1.0);
	const double n1 = scale * (2.0 - 2.0 * c * c);
	const double n2 = scale * (c * c - c / q0 + 1.0);

	const double d0 = A * c * c + B * c + 1.0;
	const double d1 = 2.0 - 2.0 * A * c * c;
	const double d2 = A * c * c - B * c + 1.0;

	coefficients[0] = n0 / d0;
	coefficients[1] = n1 / d0;
	coefficients[2] = n2 / d0;
	coefficients[3] = d1 / d0;
	coefficients[4] = d2 / d0;
}

std::vector<std::wstring> LinkwitzTransformFilter::initialize(float sampleRate, unsigned,
	std::vector<std::wstring> channelNames)
{
	biQuads.resize(channelNames.size());

	double coefficients[5];
	computeCoefficients(sampleRate, f0, q0, fp, qp, coefficients);

	// BiQuad stores the coefficients as a0 (input gain), a[0] (x1), a[1] (x2),
	// a[2] (y1), a[3] (y2) with the y terms subtracted during processing
	const double ain[4] = {coefficients[1], coefficients[2], coefficients[3], coefficients[4]};
	for (BiQuad& biQuad : biQuads)
	{
		biQuad.setCoefficients(ain, coefficients[0]);
		biQuad.removeDenormals();
	}

	TraceF(L"Linkwitz transform from %g Hz (Q %g) to %g Hz (Q %g), b0=%g b1=%g b2=%g a1=%g a2=%g",
		f0, q0, fp, qp, coefficients[0], coefficients[1], coefficients[2], coefficients[3],
		coefficients[4]);

	return channelNames;
}

#pragma AVRT_CODE_BEGIN
void LinkwitzTransformFilter::process(double** output, double** input, unsigned frameCount)
{
	for (size_t i = 0; i < biQuads.size(); i++)
	{
		const double* inputChannel = input[i];
		double* outputChannel = output[i];
		BiQuad& biQuad = biQuads[i];
		for (unsigned j = 0; j < frameCount; j++)
		{
			outputChannel[j] = biQuad.process(inputChannel[j]);
			biQuad.removeDenormals();
		}
	}
}
#pragma AVRT_CODE_END
