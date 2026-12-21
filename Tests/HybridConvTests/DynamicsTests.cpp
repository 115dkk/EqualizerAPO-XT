/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/DynamicsFilter.h"
#include "filters/FilterFactoryRegistry.h"
#include "Tests/TestHarness.h"
#include <limits>

TEST_CASE(DynamicsTests, factory)
{
	test::HarnessAccess h;
	std::wstring command = L"Limiter";
	std::wstring parameters = L"Ceiling -3 dB Release 70 ms";
	h.expect(FilterFactoryRegistry::knownConfigCommands().count(command) == 1, "limiter registered");
	DynamicsFilterFactory factory;
	auto outcome = factory.createFilter(L"", command, parameters);
	h.require(outcome.filters.size() == 1, "limiter creates one filter");
	auto& filter = outcome.filters.front();
	filter->initialize(48000, 1, {L"C"});
	double sample = 2;
	double* buffer = &sample;
	filter->process(&buffer, &buffer, 1);
	h.expect(std::abs(sample - std::pow(10.0, -3.0 / 20.0)) < 1e-12, "configured ceiling");
}

TEST_CASE(DynamicsTests, syntax)
{
	test::HarnessAccess h;
	DynamicsCommand config;
	h.require(DynamicsCommand::parse(L"Compressor", L"Threshold -16,5 dB Ratio 3 Attack 0 ms Release 120 ms", config),
		"compressor accepts decimal comma");
	h.expect(config.serialize() == L"Threshold -16.5 dB Ratio 3 Attack 0 ms Release 120 ms", "canonical compressor");
	h.require(DynamicsCommand::parse(L"Limiter", L"Ceiling -3 dB Release 70 ms", config), "parse limiter");
	h.expect(config.serialize() == L"Ceiling -3 dB Release 70 ms", "canonical limiter");
	for (const auto* bad : {L"Ceiling 1 dB Release 70 ms", L"Ceiling nan dB Release 70 ms",
		L"Ceiling -3 dB Release 0 ms", L"Ceiling -3 dB Release 70 ms extra", L"Ceiling -3 dB"})
		h.expect(!DynamicsCommand::parse(L"Limiter", bad, config), "reject invalid limiter");
	h.expect(!DynamicsCommand::parse(L"Compressor", L"Threshold -16 dB Ratio 0 Attack 3 ms Release 120 ms", config),
		"reject zero ratio");
}

TEST_CASE(DynamicsTests, linkedImpulse)
{
	test::HarnessAccess h;
	DynamicsCommand config;
	config.limiter = true;
	config.levelDb = -20;
	DynamicsFilter filter(config);
	filter.initialize(48000, 6, {L"L", L"R"});
	double left[] = {0, .01, -2, .01, 0, 0};
	double right[] = {0, 0, 1, 0, 0, 0};
	double a[6]{}, b[6]{};
	double* input[] = {left, right};
	double* output[] = {a, b};
	filter.process(output, input, 6);
	h.expect(a[0] == 0 && a[1] == .01 && std::abs(a[2] + .1) < 1e-12, "zero latency and peak ceiling");
	h.expect(std::abs(b[2] - .05) < 1e-12 && b[3] == 0, "linked gain preserves balance");
	h.expect(a[3] > .0005 && a[3] < .01, "release persists past impulse");

	filter.initialize(48000, 6, {L"L", L"R"});
	filter.process(input, input, 3);
	double* tail[] = {left + 3, right + 3};
	filter.process(tail, tail, 3);
	for (int i = 0; i < 6; ++i)
		h.expect(left[i] == a[i] && right[i] == b[i], "in-place split blocks match uninterrupted output");
}

TEST_CASE(DynamicsTests, compression)
{
	test::HarnessAccess h;
	DynamicsCommand config;
	config.levelDb = -20;
	config.ratio = 2;
	config.attackMs = 0;
	DynamicsFilter filter(config);
	filter.initialize(44100, 4, {L"C"});
	double mono[] = {.02, 1, std::numeric_limits<double>::infinity(), .5};
	double* channels[] = {mono};
	filter.process(channels, channels, 4);
	h.expect(mono[0] == .02, "quiet sample unchanged");
	h.expect(std::abs(mono[1] - std::sqrt(.1)) < 1e-12, "20 dB over threshold becomes 10 dB");
	h.expect(mono[2] == 0 && std::isfinite(mono[3]), "nonfinite input cannot poison state");
}
