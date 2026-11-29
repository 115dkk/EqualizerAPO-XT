/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "asio/RateBridge.h"
#include "../TestHarness.h"

namespace
{
	test::HarnessAccess harness;
	constexpr double pi = 3.14159265358979323846;

	uint32_t nearestPower(double wanted)
	{
		uint32_t lower = 1;
		while (lower * 2.0 <= wanted)
			lower *= 2;
		return wanted * wanted <= 2.0 * lower * lower ? lower : lower * 2;
	}

	size_t peak(const std::vector<double>& samples)
	{
		size_t position = 0;
		for (size_t frame = 1; frame < samples.size(); frame++)
		{
			if (std::abs(samples[frame]) > std::abs(samples[position]))
				position = frame;
		}
		return position;
	}

	void toneFit(const std::vector<double>& samples, double rate)
	{
		const size_t first = static_cast<size_t>(rate / 10.0);
		double ss = 0.0, cc = 0.0, sc = 0.0, ys = 0.0, yc = 0.0;
		for (size_t frame = first; frame < samples.size(); frame++)
		{
			const double angle = 2.0 * pi * 1000.0 * static_cast<double>(frame) / rate;
			const double sine = std::sin(angle), cosine = std::cos(angle);
			ss += sine * sine;
			cc += cosine * cosine;
			sc += sine * cosine;
			ys += samples[frame] * sine;
			yc += samples[frame] * cosine;
		}
		const double determinant = ss * cc - sc * sc;
		if (determinant <= 0.0 || samples.size() <= first)
		{
			harness.expect(false, "tone fit has a nondegenerate measurement interval");
			return;
		}
		const double sineGain = (ys * cc - yc * sc) / determinant;
		const double cosineGain = (yc * ss - ys * sc) / determinant;
		double error = 0.0;
		for (size_t frame = first; frame < samples.size(); frame++)
		{
			const double angle = 2.0 * pi * 1000.0 * static_cast<double>(frame) / rate;
			const double residual = samples[frame] - sineGain * std::sin(angle) - cosineGain * std::cos(angle);
			error += residual * residual;
		}
		harness.expectNear(std::hypot(sineGain, cosineGain), 0.25, 1e-8, "bridge preserves tone level");
		harness.expect(std::sqrt(error / static_cast<double>(samples.size() - first)) < 1e-8, "bridge preserves tone frequency and purity");
	}
}

TEST_CASE(RateBridgeTests, testSchedulingMatrix)
{
	const double pairs[][2] = {{44100,48000},{48000,44100},{44100,96000},{44100,192000},
		{96000,44100},{48000,96000},{44100,88200}};
	const uint32_t sizes[] = {32,64,256,441,512,2048};
	for (const auto& rates : pairs)
	{
		for (const uint32_t appFrames : sizes)
		{
			for (const bool scaled : {false, true})
			{
				const uint32_t deviceFrames = scaled ? nearestPower(appFrames * rates[1] / rates[0]) : appFrames;
				for (unsigned direction = 0; direction < 3; direction++)
				{
					const bool inputs = direction != 1, outputs = direction != 2;
					// The schedule, the queue levels and the shortfall count do not
					// depend on which channels the application opened: an unopened
					// direction still runs its converter's phase, only without the
					// FIR. Leaving both channels closed keeps 252 cases of 20000
					// periods inside a few seconds (under AddressSanitizer too);
					// the audio through opened channels is checked in the next test.
					eapo::asio::RateBridge bridge;
					bridge.prepare(rates[0], rates[1], appFrames, deviceFrames,
						inputs ? std::vector<bool>{false, false} : std::vector<bool>{},
						outputs ? std::vector<bool>{false, false} : std::vector<bool>{});
					std::vector<double> app(appFrames, 0.0), device(deviceFrames, 0.0);
					double* appPlanes[] = {app.data(), nullptr};
					double* devicePlanes[] = {device.data(), nullptr};
					uint64_t calls = 0;
					uint32_t mostCalls = 0;
					for (uint32_t period = 0; period < 20000; period++)
					{
						bridge.pushDeviceInput(devicePlanes);
						uint32_t periodCalls = 0;
						while (bridge.applicationDue() && periodCalls <= bridge.maxCallsPerPeriod())
						{
							bridge.popApplicationInput(appPlanes);
							bridge.pushApplicationOutput(appPlanes);
							periodCalls++;
						}
						mostCalls = (std::max)(mostCalls, periodCalls);
						calls += periodCalls;
						bridge.popDeviceOutput(devicePlanes);
					}
					harness.expectEqual(bridge.shortfalls(), uint64_t(0), "20,000 periods have no shortfall");
					harness.expect(mostCalls <= bridge.maxCallsPerPeriod(), "the application call bound holds");
					const double expected = 20000.0 * deviceFrames * rates[0] / rates[1];
					harness.expect(std::abs(static_cast<double>(calls * appFrames) - expected) < 2.0 * appFrames,
						"application delivery and consumption follow the exact device clock");
				}
			}
		}
		std::printf("RateBridge scheduling %.0f/%.0f: 36 cases of 20000 periods completed\n", rates[0], rates[1]);
	}
}

TEST_CASE(RateBridgeTests, testImpulseLatencyResetAndTone)
{
	for (const uint32_t appFrames : {64u, 512u, 2048u})
	{
		const uint32_t deviceFrames = nearestPower(appFrames * 48000.0 / 44100.0);
		eapo::asio::RateBridge bridge;
		bridge.prepare(44100, 48000, appFrames, deviceFrames, {true}, {true});
		std::vector<double> firstInput, firstOutput;
		for (unsigned run = 0; run < 3; run++)
		{
			bridge.reset();
			std::vector<double> appIn(appFrames), appOut(appFrames), deviceIn(deviceFrames), deviceOut(deviceFrames);
			double* appInput[] = {appIn.data()};
			double* deviceOutput[] = {deviceOut.data()};
			std::vector<double> capturedInput, capturedOutput;
			uint64_t appPosition = 0;
			const uint32_t periods = 100000u / deviceFrames;
			for (uint32_t period = 0; period < periods; period++)
			{
				for (uint32_t frame = 0; frame < deviceFrames; frame++)
				{
					const uint64_t position = static_cast<uint64_t>(period) * deviceFrames + frame;
					deviceIn[frame] = run == 2 ? 0.25 * std::sin(2.0 * pi * 1000.0 * static_cast<double>(position) / 48000.0)
						: (position == 10000 ? 0.5 : 0.0);
				}
				const double* const deviceInput[] = {deviceIn.data()};
				bridge.pushDeviceInput(deviceInput);
				while (bridge.applicationDue())
				{
					bridge.popApplicationInput(appInput);
					capturedInput.insert(capturedInput.end(), appIn.begin(), appIn.end());
					for (uint32_t frame = 0; frame < appFrames; frame++)
						appOut[frame] = run == 2 ? 0.25 * std::sin(2.0 * pi * 1000.0 * static_cast<double>(appPosition + frame) / 44100.0)
							: (appPosition + frame == 10000 ? 0.5 : 0.0);
					const double* const appOutput[] = {appOut.data()};
					bridge.pushApplicationOutput(appOutput);
					appPosition += appFrames;
				}
				bridge.popDeviceOutput(deviceOutput);
				capturedOutput.insert(capturedOutput.end(), deviceOut.begin(), deviceOut.end());
			}
			harness.expectEqual(bridge.shortfalls(), uint64_t(0), "audio runs have no shortfall");
			if (run == 0)
			{
				const double outputDelay = static_cast<double>(peak(capturedOutput)) * 44100.0 / 48000.0 - 10000.0;
				const double inputDelay = static_cast<double>(peak(capturedInput)) - 10000.0 * 44100.0 / 48000.0;
				// Both figures are exact, not bounds: the declared value is the
				// kernel delay rounded up (plus the input's silent fill), and the
				// impulse's peak is read on whole device or application frames.
				const double tolerance = 2.0;
				harness.expect(outputDelay <= bridge.outputLatencyFrames() && outputDelay >= bridge.outputLatencyFrames() - tolerance,
					"output impulse arrives at the declared latency");
				harness.expect(inputDelay <= bridge.inputLatencyFrames() && inputDelay >= bridge.inputLatencyFrames() - tolerance,
					"input impulse arrives at the declared latency");
				firstInput = capturedInput;
				firstOutput = capturedOutput;
			}
			else if (run == 1)
			{
				harness.expect(capturedInput.size() == firstInput.size() && std::memcmp(capturedInput.data(), firstInput.data(), firstInput.size() * sizeof(double)) == 0,
					"reset restores input bit for bit");
				harness.expect(capturedOutput.size() == firstOutput.size() && std::memcmp(capturedOutput.data(), firstOutput.data(), firstOutput.size() * sizeof(double)) == 0,
					"reset restores output bit for bit");
			}
			else
			{
				toneFit(capturedInput, 44100);
				toneFit(capturedOutput, 48000);
			}
		}
	}
}

TEST_CASE(RateBridgeTests, testUnopenedChannelsAndShortfall)
{
	eapo::asio::RateBridge bridge;
	bridge.prepare(44100, 48000, 64, 64, {false}, {false});
	std::vector<double> application(64, 0.75), device(64, 0.5);
	double* const applicationPlanes[] = {application.data()};
	double* const devicePlanes[] = {device.data()};
	uint64_t calls = 0;
	bool silent = true;
	for (unsigned period = 0; period < 1000; period++)
	{
		bridge.pushDeviceInput(devicePlanes);
		while (bridge.applicationDue())
		{
			bridge.popApplicationInput(applicationPlanes);
			for (const double sample : application)
				silent = silent && sample == 0.0;
			std::fill(application.begin(), application.end(), 0.75);
			bridge.pushApplicationOutput(applicationPlanes);
			calls++;
		}
		bridge.popDeviceOutput(devicePlanes);
		for (const double sample : device)
			silent = silent && sample == 0.0;
		std::fill(device.begin(), device.end(), 0.5);
	}
	harness.expect(silent && calls > 900, "unopened channels stay silent while the exact scheduling phase advances");
	harness.expectEqual(bridge.shortfalls(), uint64_t(0), "unopened channels have no queue shortfall");
	bridge.reset();
	bridge.popDeviceOutput(devicePlanes);
	harness.expectEqual(bridge.shortfalls(), uint64_t(1), "a deliberately early pop counts one shortfall");
	harness.expect(std::all_of(device.begin(), device.end(), [](double sample) {return sample == 0.0;}),
		"a deliberately early pop supplies silence");
}
