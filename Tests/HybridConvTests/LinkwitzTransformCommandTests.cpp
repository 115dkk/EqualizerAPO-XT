/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Round-trip tests for the shared "LinkwitzTransform:" config-line codec
	(filters/LinkwitzTransformCommand.{h,cpp}) and the transform design, which
	the engine factory and the Editor GUI both consume.
*/

#include <cmath>
#include <string>

#include "engine/IFilterFactory.h"
#include "filters/LinkwitzTransformCommand.h"
#include "filters/LinkwitzTransformFilter.h"
#include "filters/LinkwitzTransformFilterFactory.h"
#include "../TestHarness.h"

using std::wstring;

namespace
{
test::HarnessAccess harness;

bool coefficientsAreStable(const double (&coefficients)[5])
{
	// Feedback form y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2: the poles sit
	// inside the unit circle when |a2| < 1 and |a1| < 1 + a2.
	const double a1 = coefficients[3];
	const double a2 = coefficients[4];
	return std::isfinite(coefficients[0]) && std::isfinite(coefficients[1])
		&& std::isfinite(coefficients[2]) && std::isfinite(a1) && std::isfinite(a2)
		&& std::abs(a2) < 1.0 && std::abs(a1) < 1.0 + a2;
}

double dcGain(const double (&coefficients)[5])
{
	return (coefficients[0] + coefficients[1] + coefficients[2])
		/ (1.0 + coefficients[3] + coefficients[4]);
}
}

TEST_CASE(LinkwitzTransformCommandTests, testCommandRecognition)
{
	LinkwitzTransformCommand cmd;

	harness.expectTrue(
		LinkwitzTransformCommand::parse(L"LinkwitzTransform", L"f0 50 Q0 0.7 fp 30 Qp 0.7", cmd),
		"a complete LinkwitzTransform line is recognized");
	harness.expectTrue(cmd.f0 == 50.0 && cmd.q0 == 0.7 && cmd.fp == 30.0 && cmd.qp == 0.7,
		"parsed f0/Q0/fp/Qp values");

	harness.expectFalse(
		LinkwitzTransformCommand::parse(L"Preamp", L"f0 50 Q0 0.7 fp 30 Qp 0.7", cmd),
		"'Preamp' must not parse as LinkwitzTransform");
	harness.expectFalse(
		LinkwitzTransformCommand::parse(L"linkwitztransform", L"f0 50 Q0 0.7 fp 30 Qp 0.7", cmd),
		"command match is case-sensitive");
}

TEST_CASE(LinkwitzTransformCommandTests, testParameterValidation)
{
	LinkwitzTransformCommand cmd;
	wstring error;

	// All four values are required.
	harness.expectFalse(
		LinkwitzTransformCommand::parse(L"LinkwitzTransform", L"f0 50 Q0 0.7 fp 30", cmd, &error),
		"a line without Qp is rejected");
	harness.expectFalse(
		LinkwitzTransformCommand::parse(L"LinkwitzTransform", L"Q0 0.7 fp 30 Qp 0.7", cmd, &error),
		"a line without f0 is rejected");

	// Only positive values keep the transform well-defined.
	harness.expectFalse(
		LinkwitzTransformCommand::parse(L"LinkwitzTransform", L"f0 -5 Q0 0.7 fp 30 Qp 0.7", cmd, &error),
		"a negative f0 is rejected");
	harness.expectFalse(
		LinkwitzTransformCommand::parse(L"LinkwitzTransform", L"f0 50 Q0 0 fp 30 Qp 0.7", cmd, &error),
		"a zero Q0 is rejected");

	// The grammar takes a decimal comma like every other command.
	harness.expectTrue(
		LinkwitzTransformCommand::parse(L"LinkwitzTransform", L"f0 50,5 Q0 0,7 fp 30 Qp 0,7", cmd),
		"a decimal comma line parses");
	harness.expectTrue(cmd.f0 == 50.5 && cmd.q0 == 0.7, "and reads as the point-spelled values");
}

TEST_CASE(LinkwitzTransformCommandTests, testSerializationAndRoundTrip)
{
	const wstring cases[] = {
		L"f0 50 Q0 0.7 fp 30 Qp 0.7",
		L"f0 80 Q0 1.1 fp 24 Qp 0.577",
		L"f0 120 Q0 0.5 fp 40 Qp 0.6"
	};

	for (const wstring& parameters : cases)
	{
		LinkwitzTransformCommand first;
		harness.expectTrue(LinkwitzTransformCommand::parse(L"LinkwitzTransform", parameters, first),
			"round-trip input parses");
		wstring serialized = first.serialize();

		LinkwitzTransformCommand second;
		harness.expectTrue(LinkwitzTransformCommand::parse(L"LinkwitzTransform", serialized, second),
			"serialized form parses");
		harness.expectTrue(
			first.f0 == second.f0 && first.q0 == second.q0
			&& first.fp == second.fp && first.qp == second.qp,
			"serialize/parse round trip is stable");
		harness.expectTrue(second.serialize() == serialized, "second serialization is identical");
	}
}

TEST_CASE(LinkwitzTransformCommandTests, testFactoryOutcomes)
{
	LinkwitzTransformFilterFactory factory;

	wstring command = L"LinkwitzTransform";
	wstring parameters = L"f0 50 Q0 0.7 fp 30 Qp 0.7";
	LineOutcome outcome = factory.createFilter(L"LinkwitzTransformCommandTests.txt", command, parameters);
	harness.expectTrue(outcome.kind == LineOutcome::Kind::Produced && outcome.filters.size() == 1,
		"the factory produces the filter for a complete line");

	command = L"LinkwitzTransform";
	parameters = L"f0 50 Q0 0.7";
	outcome = factory.createFilter(L"LinkwitzTransformCommandTests.txt", command, parameters);
	harness.expectTrue(outcome.kind == LineOutcome::Kind::Malformed && !outcome.reason.empty(),
		"an incomplete line is malformed with a reason");

	command = L"Preamp";
	parameters = L"f0 50 Q0 0.7 fp 30 Qp 0.7";
	outcome = factory.createFilter(L"LinkwitzTransformCommandTests.txt", command, parameters);
	harness.expectTrue(outcome.kind == LineOutcome::Kind::NotMine, "another command is not the factory's");
}

TEST_CASE(LinkwitzTransformCommandTests, testCoefficientDesign)
{
	// The DC gain of the transform is the asymptotic low frequency gain
	// (f0/fp)^2, so halving the resonance frequency quarters the DC gain.
	const double sampleRate = 48000.0;
	double coefficients[5];
	LinkwitzTransformFilter::computeCoefficients(sampleRate, 50.0, 0.7, 30.0, 0.7, coefficients);
	harness.expectTrue(coefficientsAreStable(coefficients), "an ordinary design is stable");
	harness.expectNear(dcGain(coefficients), (50.0 / 30.0) * (50.0 / 30.0), 1e-9,
		"the DC gain matches (f0/fp)^2");

	// f0 at or above Nyquist would explode: the pre-warping is clamped just
	// below Nyquist instead (ported from evoeram/equalizerAPO64 5fcd099f).
	LinkwitzTransformFilter::computeCoefficients(sampleRate, 60000.0, 0.7, 30.0, 0.7, coefficients);
	harness.expectTrue(coefficientsAreStable(coefficients),
		"an f0 above Nyquist still designs a stable, finite filter");
	harness.expectNear(dcGain(coefficients),
		(0.999 * sampleRate / 2.0 / 30.0) * (0.999 * sampleRate / 2.0 / 30.0), 1e-6,
		"and the design uses the clamped f0");
}
