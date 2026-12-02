/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "asio/RatePlan.h"
#include "../TestHarness.h"

namespace
{
	test::HarnessAccess harness;
}

TEST_CASE(RatePlanTests, testDeviceFramesFollowReportedBufferLimits)
{
	using eapo::asio::rateplan::BufferLimits;
	struct Case
	{
		long frames = 0;
		double applicationRate = 0.0;
		double deviceRate = 0.0;
		BufferLimits limits;
		long expected = 0;
	};
	const Case cases[] = {
		{256, 44100, 48000, {32, 2048, 256, -1, true}, 256},
		{256, 48000, 96000, {32, 2048, 256, -1, true}, 512},
		{1, 48000, 96000, {32, 2048, 256, -1, true}, 32},
		{2048, 48000, 96000, {32, 2048, 256, -1, true}, 2048},
		// Adjacent powers have an irrational geometric midpoint. These are
		// the two representable values on opposite sides of sqrt(128 * 256).
		{1, 1, 181.01933598375615, {128, 256, 128, -1, true}, 128},
		{1, 1, 181.01933598375618, {128, 256, 128, -1, true}, 256},
		{16, 48000, 48000, {64, 250, 128, 32, true}, 64},
		{512, 48000, 48000, {64, 250, 128, 32, true}, 224},
		{100, 48000, 48000, {64, 250, 128, 32, true}, 96},
		// An exact geometric tie: 128/64 == 256/128 == 2.
		{128, 48000, 48000, {64, 256, 64, 192, true}, 64},
		{64, 44100, 48000, {32, 2048, 256, 0, true}, 256},
		{64, 44100, 48000, {32, 2048, 0, 0, true}, 64},
		{64, 44100, 48000, {32, 2048, 256, -1, false}, 64},
		{64, 44100, 48000, {0, 2048, 256, -1, true}, 64},
		{64, 44100, 48000, {256, 32, 256, -1, true}, 64},
		{64, 44100, 48000, {32, 2048, 256, -2, true}, 32}
	};
	for (const auto& entry : cases)
		harness.expectEqual(eapo::asio::rateplan::deviceFrames(entry.frames, entry.applicationRate,
			entry.deviceRate, entry.limits), entry.expected, "the literal frame count follows the reported limits");
}

TEST_CASE(RatePlanTests, testRatesAreAcceptedOnlyWhenEqualOrConvertibleInBothDirections)
{
	struct Case {double application; double device; bool allowed; bool convertible; bool accepted; bool bridge;};
	const Case cases[] = {
		{48000, 48000, false, false, true, false},
		{48000, 48000, true, false, true, false},
		{44100, 48000, true, true, true, true},
		{44100, 48000, false, true, false, true},
		{44100.5, 48000, true, false, false, true},
		{44101, 48000, true, false, false, true},
		{0, 48000, true, false, false, true}
	};
	for (const auto& entry : cases)
	{
		harness.expectEqual(eapo::asio::rateplan::convertible(entry.application, entry.device), entry.convertible,
			"conversion requires support in both directions");
		harness.expectEqual(eapo::asio::rateplan::accepts(entry.application, entry.device, entry.allowed), entry.accepted,
			"a request respects conversion permission and support");
		harness.expectEqual(eapo::asio::rateplan::needsBridge(entry.application, entry.device), entry.bridge,
			"distinct stream rates need a bridge");
	}
}

TEST_CASE(RatePlanTests, testApplicationRateAndChangeDetectionKeepTheirOwnFallbacks)
{
	struct Case {double chosen; double current; bool prepared; double requested; double reported; bool changed;};
	const Case cases[] = {
		{0, 0, false, 48000, 48000, true},
		{44100, 0, false, 44100, 44100, false},
		{0, 44100, true, 44100, 44100, false},
		{0, 44100, true, 48000, 44100, true},
		{96000, 44100, true, 96000, 44100, false},
		{96000, 44100, false, 48000, 96000, true}
	};
	for (const auto& entry : cases)
	{
		harness.expectEqual(eapo::asio::rateplan::applicationRate(48000, entry.chosen, entry.current, entry.prepared),
			entry.reported, "the reported rate follows preparation and the chosen rate");
		harness.expectEqual(eapo::asio::rateplan::rateChanged(entry.chosen, entry.current, entry.requested),
			entry.changed, "change detection compares the current application rate when none was chosen");
	}
}
