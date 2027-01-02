/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 xing-cg
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "filters/DynamicsFilter.h"
#include "engine/FilterEngine.h"
#include "filters/ConfigReaders.h"
#include "Tests/TestHarness.h"
#include <cmath>
#include <limits>
#include <string>

TEST_CASE(DynamicsTests, reader)
{
	test::HarnessAccess h;
	std::wstring command = L"Limiter";
	std::wstring parameters = L"Ceiling -3 dB Release 70 ms";
	h.expect(config::knownConfigCommands().count(command) == 1, "limiter registered");
	FilterEngine engine;
	ConfigLine line{engine, L"", command, parameters};
	auto outcome = config::readDynamics(line);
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
	h.require(DynamicsCommand::parse(L"Limiter", L"Ceiling -3 dB", config), "ceiling alone");
	h.expect(config.releaseMs == 70, "limiter template release");
	h.require(DynamicsCommand::parse(L"Compressor", L"Threshold +2,5 DB", config), "threshold alone");
	h.expect(config.serialize() == L"Threshold 2.5 dB Ratio 3 Attack 3 ms Release 120 ms", "compressor defaults");
	h.require(DynamicsCommand::parse(L"Limiter", L"Ceiling +1 db Release 0 MS", config), "positive ceiling and immediate release");
	h.expect(config.levelDb == 1 && config.releaseMs == 0, "retain explicit zero");
	h.require(DynamicsCommand::parse(L"Compressor", L"Threshold -10 Db Release 0,25 mS", config), "release alone");
	h.expect(config.ratio == 3 && config.attackMs == 3 && config.releaseMs == .25, "fractional release");
	h.require(DynamicsCommand::parse(L"Compressor", L"Threshold -10 dB Attack 2 ms", config), "attack alone");
	h.expect(config.attackMs == 2 && config.releaseMs == 120, "omitted release resets to default");
	for (const auto* bad : {L"Ceiling nan dB", L"Ceiling 1e999 dB", L"Ceiling -3 dB Release -1 ms",
		L"Ceiling -3 dB Release 70 ms extra", L"Ceiling -3 dB Release", L"Ceiling -3 dB Ratio 2",
		L"Ceiling -3 dB Release 1 ms Release 2 ms", L"Ceiling -3 dB Release 1 s"})
		h.expect(!DynamicsCommand::parse(L"Limiter", bad, config), "reject invalid limiter");
	for (const auto* bad : {L"Threshold 0 dB Ratio 0.99", L"Threshold 0 dB Attack -1 ms",
		L"Threshold 0 dB Release -0.1 ms", L"Threshold 0 dB Attack inf ms", L"Threshold 0 dB Knee 1"})
		h.expect(!DynamicsCommand::parse(L"Compressor", bad, config), "reject invalid compressor");
	h.expect(!DynamicsCommand::parse(L"Compressor", L"Threshold -16 dB Ratio 0 Attack 3 ms Release 120 ms", config),
		"reject zero ratio");
}

TEST_CASE(DynamicsTests, readsWhatIsClear)
{
	test::HarnessAccess h;
	DynamicsCommand config;
	std::wstring error = L"stale";
	h.require(DynamicsCommand::parse(L"Compressor", L"release 80ms RATIO 4:1 Threshold -20dB attack 1", config, &error),
		"any order and case, attached and missing units");
	h.expect(error.empty() && config.serialize() == L"Threshold -20 dB Ratio 4 Attack 1 ms Release 80 ms", "every value is read");
	h.require(DynamicsCommand::parse(L"Limiter", L"Ceiling -1 Release 5", config), "a number without its unit");
	h.expect(config.serialize() == L"Ceiling -1 dB Release 5 ms", "takes the only unit there is");
	for (const bool limiter : {false, true})
	{
		const DynamicsCommand defaults = DynamicsCommand::defaults(limiter);
		h.require(DynamicsCommand::parse(limiter ? L"Limiter" : L"Compressor", defaults.serialize(), config), "the template is a valid line");
		h.expect(config.serialize() == defaults.serialize(), "and says the defaults");
	}
}

TEST_CASE(DynamicsTests, saysWhatIsWrong)
{
	test::HarnessAccess h;
	const struct { const wchar_t* command; const wchar_t* parameters; const wchar_t* reason; } lines[] = {
		{L"Limiter", L"", L"Ceiling is missing, as in \"Ceiling -3 dB Release 70 ms\""},
		{L"Compressor", L"Ratio 4", L"Threshold is missing"},
		{L"Limiter", L"Threshold -3 dB", L"unknown setting Threshold; the settings are Ceiling, Release"},
		{L"Compressor", L"Threshold loud", L"Threshold needs a number, not \"loud\""},
		{L"Compressor", L"Threshold -16 dB Attack 3 s", L"unknown setting s"},
		{L"Compressor", L"Threshold -16 dB Attack 3s", L"Attack needs a number, not \"3s\""},
		{L"Compressor", L"Threshold -16 dB Ratio 0,5", L"Ratio must be at least 1"},
		{L"Compressor", L"Threshold -16 dB threshold -3 dB", L"Threshold appears more than once"},
		{L"Limiter", L"Ceiling 9000 dB", L"Ceiling is out of range"},
		{L"Limiter", L"Ceiling -3 dB Release -1 ms", L"Release cannot be negative"},
	};
	for (size_t index = 0; const auto& line : lines)
	{
		DynamicsCommand config;
		config.ratio = 7;
		std::wstring error;
		h.expect(!DynamicsCommand::parse(line.command, line.parameters, config, &error) && error.starts_with(line.reason),
			"the reason of refused line " + std::to_string(index));
		h.expect(config.ratio == 7, "a refused line changes nothing");
		++index;
	}
	std::wstring error = L"stale";
	DynamicsCommand config;
	h.expect(!DynamicsCommand::parse(L"Preamp", L"-3 dB", config, &error) && error.empty(), "a foreign command has no error");
}

TEST_CASE(DynamicsTests, immediateRelease)
{
	test::HarnessAccess h;
	DynamicsCommand config;
	h.require(DynamicsCommand::parse(L"Limiter", L"Ceiling +3 dB Release 0 ms", config), "zero release");
	DynamicsFilter filter(config);
	filter.initialize(48000, 3, {L"C"});
	double mono[] = {2, 1.1, .25};
	double* channels[] = {mono};
	filter.process(channels, channels, 3);
	h.expect(std::abs(mono[0] - std::pow(10.0, 3.0 / 20.0)) < 1e-12, "limit above full scale");
	h.expect(mono[1] == 1.1 && mono[2] == .25, "immediate release restores gain on the next sample");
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

	DynamicsFilter split(config);
	split.initialize(48000, 6, {L"L", L"R"});
	split.process(input, input, 3);
	double* tail[] = {left + 3, right + 3};
	split.process(tail, tail, 3);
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
