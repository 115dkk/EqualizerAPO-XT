/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <array>

#include "runtime/ipc/SendRing.h"
#include "runtime/ipc/SendRingPosix.h"
#include "Tests/TestHarness.h"

TEST_CASE(EngineOrchestrationTests, namedPosixMappingsShareSamplesUntilTheSenderCloses)
{
	using namespace eapo::ipc::send;
	const std::wstring name = L"SendRingPosixTests.roundTrip";
	{
		SendRingPosix sender(name, L"");
		SendWriterCore writer(sender.region());
		writer.publish({42, 48000, 4, 4, MixMode::Replace, {L"L"}}, 1'000'000);

		SendRingPosix receiver(name, L"");
		const auto plan = prepareAttach(receiver.region(), 48000, 4, {L"L"}, 100);
		harness.require(plan.ok && plan.senderId == 42, "the second mapping sees the published sender");
		SendReaderCore reader(receiver.region(), plan, 48000, 4);

		const float samples[] = {0.25f, -0.5f, 0.75f, -1.0f};
		const float* input[] = {samples};
		writer.write(input, 1, 4, 200);
		std::array<double, 4> output{};
		double* channels[] = {output.data()};
		harness.require(reader.read(channels, 1, 4, 200) == SendReaderCore::Status::Delivered,
			"the receiver gets the first complete block");
		harness.expect(output == std::array<double, 4>{0.25, -0.5, 0.75, -1.0},
			"the second mapping preserves every sample in order");

		writer.close();
		harness.expect(reader.read(channels, 1, 4, 300) == SendReaderCore::Status::SenderGone,
			"closing the sender detaches the reader");
	}
	SendRingPosix reopened(name, L"");
	const auto* header = static_cast<const Header*>(reopened.region());
	harness.expect(platform::loadAcquire(&header->magic) == 0,
		"after both mappings detach the same name creates an empty region");
}
