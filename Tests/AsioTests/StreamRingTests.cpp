/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	StreamRing over one process: a heap region, unnamed events, and a
	consumer thread that plays the engine host. What the wrapper-daemon
	handoff must guarantee is pinned here, before any second process exists:
	readiness, in-order completion, Done/Late/Gone, slot reuse, the drop rule
	when the consumer falls two behind, and the pipelined shape.
*/

#include <atomic>
#include <cmath>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "asio/StreamRing.h"
#include "../TestHarness.h"

using eapo::asio::Direction;
using eapo::asio::StreamFormat;
using eapo::ipc::RingConsumer;
using eapo::ipc::RingFault;
namespace RingGeometry = eapo::ipc::RingGeometry;
using eapo::ipc::RingProducer;
using eapo::ipc::RingState;
using eapo::ipc::RingSync;
using eapo::ipc::RingWait;

namespace
{
	test::HarnessAccess harness;

	struct Region
	{
		std::vector<unsigned char> bytes;
		HANDLE work[2] = {};
		HANDLE done[2] = {};
		HANDLE ready = nullptr;
		HANDLE consumerPeer = nullptr;   // signals "the producer died" to the consumer
		HANDLE producerPeer = nullptr;   // signals "the consumer died" to the producer

		explicit Region(const StreamFormat& format)
			: bytes(RingGeometry::totalBytes(format) + 64, 0xCD)
		{
			for (int i = 0; i < 2; i++)
			{
				work[i] = CreateEventW(nullptr, FALSE, FALSE, nullptr);
				done[i] = CreateEventW(nullptr, FALSE, FALSE, nullptr);
			}
			ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			consumerPeer = CreateEventW(nullptr, TRUE, FALSE, nullptr);
			producerPeer = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		}

		~Region()
		{
			for (int i = 0; i < 2; i++)
			{
				CloseHandle(work[i]);
				CloseHandle(done[i]);
			}
			CloseHandle(ready);
			CloseHandle(consumerPeer);
			CloseHandle(producerPeer);
		}

		Region(const Region&) = delete;
		Region& operator=(const Region&) = delete;

		void* base()
		{
			// 64-byte aligned start inside the over-allocated vector.
			uintptr_t address = reinterpret_cast<uintptr_t>(bytes.data());
			address = (address + 63) & ~static_cast<uintptr_t>(63);
			return reinterpret_cast<void*>(address);
		}

		RingSync producerSync() const
		{
			RingSync sync;
			sync.work[0] = work[0];
			sync.work[1] = work[1];
			sync.done[0] = done[0];
			sync.done[1] = done[1];
			sync.ready = ready;
			sync.peer = producerPeer;
			return sync;
		}

		RingSync consumerSync() const
		{
			RingSync sync = producerSync();
			sync.peer = consumerPeer;
			return sync;
		}
	};

	StreamFormat stereoFormat(uint32_t frames = 64, uint32_t inputs = 2)
	{
		StreamFormat format;
		format.sampleRate = 48000.0;
		format.frames = frames;
		format.channels[0] = 2;
		format.channels[1] = inputs;
		return format;
	}

	// The engine host stand-in: multiplies every sample by `gain`, sleeps
	// `delayUs` per block when asked, and dies (leaves without releasing)
	// at `dieAtSequence`.
	struct ConsumerThread
	{
		Region& region;
		double gain = 0.5;
		std::atomic<uint32_t> delayUs{0};
		std::atomic<uint32_t> dieAtSequence{0};
		std::atomic<uint32_t> served{0};
		std::atomic<bool> finished{false};
		std::vector<uint32_t> order;
		std::thread thread;

		explicit ConsumerThread(Region& region)
			: region(region)
		{
		}

		void start()
		{
			thread = std::thread([this] {
				RingConsumer consumer(region.base(), region.bytes.size(), region.consumerSync());
				if (!consumer.valid())
				{
					consumer.setState(RingState::Fault, RingFault::LayoutMismatch);
					finished = true;
					return;
				}
				consumer.setConsumerPid(4242);
				consumer.setState(RingState::Ready);
				RingConsumer::Acquired acquired;
				while (consumer.acquire(acquired, 2000))
				{
					if (dieAtSequence != 0 && acquired.sequence == dieAtSequence)
					{
						SetEvent(region.producerPeer);   // the "process" is gone
						finished = true;
						return;
					}
					if (delayUs != 0)
						std::this_thread::sleep_for(std::chrono::microseconds(delayUs.load()));
					const StreamFormat& format = consumer.format();
					const size_t samples = static_cast<size_t>(format.channelCount(acquired.direction)) * format.frames;
					for (size_t i = 0; i < samples; i++)
						acquired.slot[i] *= gain;
					order.push_back(acquired.sequence);
					consumer.release(acquired);
					served++;
				}
				finished = true;
			});
		}

		void join()
		{
			if (thread.joinable())
				thread.join();
		}
	};

	void fillSlot(double* slot, size_t samples, double value)
	{
		for (size_t i = 0; i < samples; i++)
			slot[i] = value + static_cast<double>(i) * 0.001;
	}

	bool slotIs(const double* slot, size_t samples, double value, double gain)
	{
		for (size_t i = 0; i < samples; i++)
		{
			const double expected = (value + static_cast<double>(i) * 0.001) * gain;
			if (std::fabs(slot[i] - expected) > 1e-5)
				return false;
		}
		return true;
	}

	TEST_CASE(StreamRingTests, testGeometry)
	{
		StreamFormat format = stereoFormat(64, 0);
		harness.expect(RingGeometry::validFormat(format), "a normal output format is valid");
		harness.expectEqual(RingGeometry::slotBytes(format, Direction::Output), 1024u, "2 x 64 doubles occupy 1024 bytes");
		harness.expectEqual(RingGeometry::slotBytes(format, Direction::Input), 0u, "a disabled direction has no slot");
		harness.expectEqual(RingGeometry::totalBytes(format), 512u + 2048u, "header plus two output slots");
		format.channels[1] = 3;
		format.frames = 7;
		harness.expectEqual(RingGeometry::slotBytes(format, Direction::Input), 192u, "3 x 7 doubles (168 bytes) round up to 192");
		harness.expectEqual(sizeof(eapo::ipc::RingHeader), eapo::ipc::ringHeaderBytes, "the header is 512 bytes");
	}

	TEST_CASE(StreamRingTests, testInvalidGeometryIsRejected)
	{
		const auto rejectedByConsumer = [](const StreamFormat& invalid) {
			StreamFormat valid = stereoFormat();
			Region region(valid);
			RingProducer producer(region.base(), valid, 1, region.producerSync());
			static_cast<eapo::ipc::RingHeader*>(region.base())->format = invalid;
			RingConsumer consumer(region.base(), region.bytes.size(), region.consumerSync());
			return !consumer.valid();
		};

		{
			StreamFormat oldLayout = stereoFormat();
			Region oldRegion(oldLayout);
			RingProducer oldProducer(oldRegion.base(), oldLayout, 1, oldRegion.producerSync());
			static_cast<eapo::ipc::RingHeader*>(oldRegion.base())->layoutVersion = 1;
			RingConsumer oldConsumer(oldRegion.base(), oldRegion.bytes.size(), oldRegion.consumerSync());
			harness.expectFalse(oldConsumer.valid(), "the double-plane consumer refuses a version 1 float32 ring");
			oldProducer.close();
		}

		StreamFormat tooManyChannels = stereoFormat();
		tooManyChannels.channels[0] = eapo::ipc::maxRingChannels + 1;
		harness.expectFalse(RingGeometry::validFormat(tooManyChannels), "a channel count over the ring bound is invalid");
		harness.expect(rejectedByConsumer(tooManyChannels), "the consumer rejects a channel count over the ring bound");

		StreamFormat tooManyFrames = stereoFormat(eapo::ipc::maxRingFrames + 1);
		harness.expectFalse(RingGeometry::validFormat(tooManyFrames), "a frame count over the ring bound is invalid");
		harness.expect(rejectedByConsumer(tooManyFrames), "the consumer rejects a frame count over the ring bound");

		StreamFormat valid = stereoFormat();
		Region region(valid);
		RingProducer producer(region.base(), valid, 1, region.producerSync());
		eapo::ipc::RingHeader* header = static_cast<eapo::ipc::RingHeader*>(region.base());
		header->totalBytes -= static_cast<uint32_t>(eapo::ipc::ringAlignment);
		RingConsumer consumer(region.base(), region.bytes.size(), region.consumerSync());
		harness.expectFalse(consumer.valid(), "the consumer rejects a totalBytes value that disagrees with the format");
	}

	// Audit #348 TD-16: the consumer checked only that each slot ended inside
	// totalBytes, never that the lane geometry was the one the format gives,
	// and it read neither the strings' termination nor the sample rate. Every
	// header below keeps frames and channels, so totalBytes still matches and
	// the rejection comes from the new checks.
	TEST_CASE(StreamRingTests, testHeaderGeometryAndFieldsAreChecked)
	{
		const auto consumerAccepts = [](const auto& corrupt) {
			StreamFormat valid = stereoFormat();
			Region region(valid);
			RingProducer producer(region.base(), valid, 1, region.producerSync());
			corrupt(*static_cast<eapo::ipc::RingHeader*>(region.base()));
			RingConsumer consumer(region.base(), region.bytes.size(), region.consumerSync());
			return consumer.valid();
		};

		harness.expect(consumerAccepts([](eapo::ipc::RingHeader&) {}), "an untouched header is accepted");
		harness.expectFalse(consumerAccepts([](eapo::ipc::RingHeader& header) {
			header.lanes[0].slotBytes = 0;
		}), "a lane whose slotBytes is zero instead of the format's size is rejected");
		harness.expectFalse(consumerAccepts([](eapo::ipc::RingHeader& header) {
			header.lanes[0].slotBytes = 0;
			header.lanes[0].slotOffset[0] = header.totalBytes;
			header.lanes[0].slotOffset[1] = header.totalBytes;
		}), "zero slot bytes at an offset equal to totalBytes (which passed the old end check) is rejected");
		harness.expectFalse(consumerAccepts([](eapo::ipc::RingHeader& header) {
			header.lanes[1].slotOffset[1] = header.totalBytes;
		}), "a slot offset at the end of the ring is rejected");
		harness.expectFalse(consumerAccepts([](eapo::ipc::RingHeader& header) {
			header.lanes[0].slotOffset[1] = header.lanes[0].slotOffset[0];
		}), "two slots at one offset are rejected");

		StreamFormat unterminatedName = stereoFormat();
		for (wchar_t& c : unterminatedName.deviceName)
			c = L'A';
		harness.expectFalse(RingGeometry::validFormat(unterminatedName), "a device name without a NUL in its field is invalid");
		harness.expectFalse(consumerAccepts([&](eapo::ipc::RingHeader& header) {
			header.format = unterminatedName;
		}), "the consumer rejects a device name without a NUL");

		StreamFormat unterminatedGuid = stereoFormat();
		for (wchar_t& c : unterminatedGuid.deviceGuid)
			c = L'{';
		harness.expectFalse(RingGeometry::validFormat(unterminatedGuid), "a device GUID without a NUL in its field is invalid");
		harness.expectFalse(consumerAccepts([&](eapo::ipc::RingHeader& header) {
			header.format = unterminatedGuid;
		}), "the consumer rejects a device GUID without a NUL");

		StreamFormat fullName = stereoFormat();
		for (size_t i = 0; i + 1 < sizeof(fullName.deviceName) / sizeof(wchar_t); i++)
			fullName.deviceName[i] = L'A';
		harness.expect(RingGeometry::validFormat(fullName), "a name that fills its field up to the last NUL is valid");

		const double rates[] = {0.0, -48000.0, 999.0, 1000001.0, 1e300, std::nan(""), HUGE_VAL};
		const char* const names[] = {"zero", "negative", "below 1 kHz", "above 1 MHz", "absurd", "NaN", "infinite"};
		for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
		{
			StreamFormat badRate = stereoFormat();
			badRate.sampleRate = rates[i];
			harness.expectFalse(RingGeometry::validFormat(badRate), std::string("a ") + names[i] + " sample rate is invalid");
			harness.expectFalse(consumerAccepts([&](eapo::ipc::RingHeader& header) {
				header.format.sampleRate = rates[i];
			}), std::string("the consumer rejects a ") + names[i] + " sample rate");
		}
		const double supported[] = {eapo::ipc::minRingSampleRate, 8000.0, 44100.0, 192000.0, 768000.0, eapo::ipc::maxRingSampleRate};
		for (double rate : supported)
		{
			StreamFormat format = stereoFormat();
			format.sampleRate = rate;
			harness.expect(RingGeometry::validFormat(format), "a " + std::to_string(static_cast<long>(rate)) + " Hz stream is valid");
		}
	}

	// Audit #467 TD-53: shared layout words are untrusted after attach. The
	// producer must keep writing the slot it validated at construction even if
	// another process rewrites the header before a later block.
	TEST_CASE(StreamRingTests, testProducerKeepsItsSlotLayoutCopy)
	{
		StreamFormat format = stereoFormat(1, 0);
		format.channels[0] = 1;
		const uint32_t totalBytes = RingGeometry::totalBytes(format);
		std::vector<unsigned char> storage(totalBytes + 2 * eapo::ipc::ringAlignment, 0xCD);
		uintptr_t address = reinterpret_cast<uintptr_t>(storage.data());
		address = (address + eapo::ipc::ringAlignment - 1) & ~static_cast<uintptr_t>(eapo::ipc::ringAlignment - 1);
		auto* base = reinterpret_cast<unsigned char*>(address);
		RingSync sync;
		RingProducer producer(base, format, 1, sync);
		eapo::ipc::RingHeader* header = reinterpret_cast<eapo::ipc::RingHeader*>(base);
		const uint32_t originalOffset = header->lanes[0].slotOffset[1];
		// The ring stores double blocks in its byte mapping; the slot is
		// aligned by the ring's own geometry.
		// cppcheck-suppress invalidPointerCast
		const double* const originalSlot = reinterpret_cast<const double*>(base + originalOffset);

		header->lanes[0].slotOffset[1] = totalBytes;
		header->lanes[0].slotBytes = sizeof(double);
		double* const block = producer.slot(Direction::Output, 1);
		block[0] = 0.25;
		producer.publish(Direction::Output, 1);

		bool guardUntouched = true;
		for (size_t i = 0; i < eapo::ipc::ringAlignment; i++)
			guardUntouched = guardUntouched && base[totalBytes + i] == 0xCD;
		harness.expect(block == originalSlot, "the producer uses the slot offset copied at construction");
		harness.expect(originalSlot[0] == 0.25f, "the block is written into the original slot");
		harness.expect(guardUntouched, "bytes outside the ring stay untouched after the shared layout is corrupted");
		producer.close();
	}

	// The slot a block lives in comes from the geometry computed at attach,
	// so a producer that rewrites slotOffset afterwards moves nothing.
	TEST_CASE(StreamRingTests, testLaterSlotOffsetChangeHasNoEffect)
	{
		StreamFormat format = stereoFormat(64, 0);
		format.outputPcmBits = 24;
		Region region(format);
		RingProducer producer(region.base(), format, 1, region.producerSync());
		RingConsumer consumer(region.base(), region.bytes.size(), region.consumerSync());
		harness.require(consumer.valid(), "the consumer accepts the ring");
		harness.expectEqual(consumer.format().outputPcmBits, 24u, "the PCM depth crosses the shared ring header");
		consumer.setState(RingState::Ready);
		const unsigned char* base = static_cast<const unsigned char*>(region.base());
		eapo::ipc::RingHeader* header = static_cast<eapo::ipc::RingHeader*>(region.base());
		const uint32_t slot0 = header->lanes[0].slotOffset[0];
		const uint32_t slot1 = header->lanes[0].slotOffset[1];

		RingConsumer::Acquired acquired = {};
		producer.publish(Direction::Output, 1);
		harness.require(consumer.acquire(acquired, 1000), "seq 1 is acquired");
		harness.expect(reinterpret_cast<const unsigned char*>(acquired.slot) == base + slot1, "seq 1 lives in slot 1");
		consumer.release(acquired);

		header->lanes[0].slotOffset[0] = header->totalBytes - 4;
		header->lanes[0].slotOffset[1] = 0;
		producer.publish(Direction::Output, 2);
		harness.require(consumer.acquire(acquired, 1000), "seq 2 is acquired");
		harness.expect(reinterpret_cast<const unsigned char*>(acquired.slot) == base + slot0,
			"seq 2 still lives in slot 0 after the header's offsets were rewritten");
		consumer.release(acquired);
		producer.publish(Direction::Output, 3);
		harness.require(consumer.acquire(acquired, 1000), "seq 3 is acquired");
		harness.expect(reinterpret_cast<const unsigned char*>(acquired.slot) == base + slot1, "and seq 3 in slot 1");
		consumer.release(acquired);

		header->format.frames = 1;
		header->format.channels[0] = 64;
		header->format.outputPcmBits = 16;
		harness.expectEqual(consumer.format().frames, 64u, "the format the consumer serves is its own copy");
		harness.expectEqual(consumer.format().channels[0], 2u, "channels too");
		harness.expectEqual(consumer.format().outputPcmBits, 24u, "the copied PCM depth is not read again from shared memory");
		producer.close();
	}

	// The serving loop's --trace-slow diagnostic measures a block's wake-up
	// from the producer's publish time, which acquire hands over with the block.
	TEST_CASE(StreamRingTests, testAcquiredCarriesThePublishTime)
	{
		StreamFormat format = stereoFormat(64, 2);
		Region region(format);
		RingProducer producer(region.base(), format, 1, region.producerSync());
		RingConsumer consumer(region.base(), region.bytes.size(), region.consumerSync());
		harness.require(consumer.valid(), "the consumer accepts the ring");
		consumer.setState(RingState::Ready);
		const eapo::ipc::RingHeader* header = static_cast<const eapo::ipc::RingHeader*>(region.base());

		RingConsumer::Acquired acquired = {};
		producer.publish(Direction::Input, 1);
		harness.require(consumer.acquire(acquired, 1000), "seq 1 is acquired");
		harness.expect(acquired.direction == Direction::Input, "on the lane it was published on");
		harness.expect(acquired.publishTick != 0, "with a publish time");
		harness.expect(acquired.publishTick == header->publishTick[static_cast<unsigned>(Direction::Input)],
			"the one the producer wrote for that lane");
		harness.expect(acquired.publishTick <= header->acquireTick[static_cast<unsigned>(Direction::Input)],
			"and not after the acquire");
		harness.expectEqual(acquired.behind, 0u, "nothing was published after it");
		consumer.release(acquired);

		// A consumer a block behind: the lane's publish time is the later
		// block's, and the count says so.
		producer.publish(Direction::Input, 2);
		producer.publish(Direction::Input, 3);
		harness.require(consumer.acquire(acquired, 1000), "seq 2 is acquired");
		harness.expectEqual(acquired.sequence, 2u, "in order");
		harness.expectEqual(acquired.behind, 1u, "seq 3 was published after it");
		consumer.release(acquired);
		harness.require(consumer.acquire(acquired, 1000), "seq 3 is acquired");
		harness.expectEqual(acquired.behind, 0u, "and seq 3 is the latest");
		consumer.release(acquired);
		producer.close();
	}

	TEST_CASE(StreamRingTests, testReadinessAndInOrderService)
	{
		StreamFormat format = stereoFormat();
		Region region(format);
		RingProducer producer(region.base(), format, 1111, region.producerSync());
		harness.expect(producer.state() == RingState::Announced, "the producer announces");
		harness.expect(producer.waitReady(50) == RingState::Announced, "no consumer: waitReady times out on Announced");

		ConsumerThread consumer(region);
		consumer.start();
		harness.expect(producer.waitReady(5000) == RingState::Ready, "the consumer becomes Ready");
		harness.expectEqual(producer.consumerPid(), 4242u, "the consumer wrote its pid");

		const size_t samples = 2 * 64;
		for (uint32_t seq = 1; seq <= 5; seq++)
		{
			harness.require(producer.canPublish(Direction::Output, seq), "slot free for seq " + std::to_string(seq));
			fillSlot(producer.slot(Direction::Output, seq), samples, static_cast<double>(seq));
			producer.publish(Direction::Output, seq);
			harness.expect(producer.wait(Direction::Output, seq, 1000000) == RingWait::Done, "seq " + std::to_string(seq) + " is Done");
			harness.expect(slotIs(producer.slot(Direction::Output, seq), samples, static_cast<double>(seq), 0.5f), "seq " + std::to_string(seq) + " came back processed");
		}
		fillSlot(producer.slot(Direction::Input, 1), samples, 9.0f);
		producer.publish(Direction::Input, 1);
		harness.expect(producer.wait(Direction::Input, 1, 1000000) == RingWait::Done, "the input lane is served too");
		harness.expect(slotIs(producer.slot(Direction::Input, 1), samples, 9.0f, 0.5f), "the input block came back processed");

		producer.close();
		consumer.join();
		harness.expectEqual(consumer.served.load(), 6u, "six blocks were served");
		harness.expect(consumer.order == std::vector<uint32_t>({1, 2, 3, 4, 5, 1}), "blocks were served in publication order");
	}

	TEST_CASE(StreamRingTests, testLateThenCatchUp)
	{
		StreamFormat format = stereoFormat(64, 0);
		Region region(format);
		RingProducer producer(region.base(), format, 1, region.producerSync());
		ConsumerThread consumer(region);
		consumer.delayUs = 20000;
		consumer.start();
		harness.require(producer.waitReady(5000) == RingState::Ready, "ready");

		const size_t samples = 2 * 64;
		fillSlot(producer.slot(Direction::Output, 1), samples, 1.0f);
		producer.publish(Direction::Output, 1);
		harness.expect(producer.wait(Direction::Output, 1, 500) == RingWait::Late, "a 20 ms consumer misses a 500 us budget");
		harness.expect(producer.wait(Direction::Output, 1, 0) == RingWait::Late, "a zero budget answers at once");
		// Seq 2 uses the other slot: publishable while seq 1 is still in flight.
		harness.expect(producer.canPublish(Direction::Output, 2), "seq 2 may be published while seq 1 is late");
		fillSlot(producer.slot(Direction::Output, 2), samples, 2.0f);
		producer.publish(Direction::Output, 2);
		// Seq 3 would reuse slot 1, which the consumer may still be reading.
		harness.expectFalse(producer.canPublish(Direction::Output, 3), "seq 3 must wait for seq 1 to complete");
		harness.expect(producer.wait(Direction::Output, 2, 2000000) == RingWait::Done, "seq 2 completes once the consumer catches up");
		harness.expect(producer.completed(Direction::Output, 1), "seq 1 was completed too, in order");
		harness.expect(producer.canPublish(Direction::Output, 3), "seq 3 is publishable now");
		harness.expect(slotIs(producer.slot(Direction::Output, 1), samples, 1.0f, 0.5f), "the late block was still processed");
		harness.expect(slotIs(producer.slot(Direction::Output, 2), samples, 2.0f, 0.5f), "and the next one");

		producer.close();
		consumer.join();
		harness.expect(consumer.order == std::vector<uint32_t>({1, 2}), "the consumer never skipped the late block");
	}

	TEST_CASE(StreamRingTests, testGoneWhenTheConsumerDies)
	{
		StreamFormat format = stereoFormat(32, 0);
		Region region(format);
		RingProducer producer(region.base(), format, 1, region.producerSync());
		ConsumerThread consumer(region);
		consumer.dieAtSequence = 2;
		consumer.start();
		harness.require(producer.waitReady(5000) == RingState::Ready, "ready");

		producer.publish(Direction::Output, 1);
		harness.expect(producer.wait(Direction::Output, 1, 1000000) == RingWait::Done, "seq 1 is served");
		producer.publish(Direction::Output, 2);
		harness.expect(producer.wait(Direction::Output, 2, 5000000) == RingWait::Gone, "the peer handle turns the wait into Gone");
		producer.close();
		consumer.join();
	}

	TEST_CASE(StreamRingTests, testFaultAndClosingReachTheProducer)
	{
		{
			StreamFormat format = stereoFormat(16, 0);
			Region region(format);
			RingProducer producer(region.base(), format, 1, region.producerSync());
			// Corrupt the magic so the consumer refuses the layout.
			static_cast<eapo::ipc::RingHeader*>(region.base())->layoutVersion = 99;
			ConsumerThread consumer(region);
			consumer.start();
			harness.expect(producer.waitReady(5000) == RingState::Fault, "a layout mismatch is reported as Fault");
			harness.expect(producer.fault() == RingFault::LayoutMismatch, "with the mismatch code");
			consumer.join();
		}
		{
			StreamFormat format = stereoFormat(16, 0);
			Region region(format);
			RingProducer producer(region.base(), format, 1, region.producerSync());
			ConsumerThread consumer(region);
			consumer.start();
			harness.require(producer.waitReady(5000) == RingState::Ready, "ready");
			producer.close();
			consumer.join();
			harness.expect(consumer.finished.load(), "close() wakes a consumer that was waiting for work");
			harness.expect(producer.wait(Direction::Output, 1, 100) == RingWait::Gone, "waiting after close is Gone");
		}
	}

	TEST_CASE(StreamRingTests, testConsumerSeesProducerDeath)
	{
		StreamFormat format = stereoFormat(16, 0);
		Region region(format);
		RingProducer producer(region.base(), format, 1, region.producerSync());
		ConsumerThread consumer(region);
		consumer.start();
		harness.require(producer.waitReady(5000) == RingState::Ready, "ready");
		producer.publish(Direction::Output, 1);
		harness.expect(producer.wait(Direction::Output, 1, 1000000) == RingWait::Done, "seq 1 served");
		SetEvent(region.consumerPeer);       // the DAW process vanished
		consumer.join();
		harness.expect(consumer.finished.load(), "the consumer leaves when the producer's process handle signals");
	}

	TEST_CASE(StreamRingTests, testSequenceWrapKeepsOwnedSlotsBusy)
	{
		StreamFormat format = stereoFormat(16, 0);
		Region region(format);
		RingProducer producer(region.base(), format, 1, region.producerSync());
		RingConsumer consumer(region.base(), region.bytes.size(), region.consumerSync());
		harness.require(consumer.valid(), "the wrap fixture accepts the ring");
		consumer.setState(RingState::Ready);
		eapo::ipc::RingHeader* header = static_cast<eapo::ipc::RingHeader*>(region.base());
		eapo::ipc::RingLane& lane = header->lanes[static_cast<unsigned>(Direction::Output)];
		constexpr uint32_t beforeFirst = 0xfffffffdu;
		WriteRelease(&lane.sequence, static_cast<LONG>(beforeFirst));
		WriteRelease(&lane.completed, static_cast<LONG>(beforeFirst));

		RingConsumer::Acquired first = {};
		RingConsumer::Acquired second = {};
		RingConsumer::Acquired third = {};
		RingConsumer::Acquired fourth = {};
		harness.require(producer.canPublish(Direction::Output, 0xfffffffeu), "the first near-wrap slot is free");
		producer.publish(Direction::Output, 0xfffffffeu);
		harness.require(consumer.acquire(first, 0), "the consumer acquires sequence 0xfffffffe");
		harness.expectEqual(first.sequence, 0xfffffffeu, "the near-wrap sequence is acquired in order");
		harness.require(producer.canPublish(Direction::Output, 0xffffffffu), "the other slot is free near wrap");
		producer.publish(Direction::Output, 0xffffffffu);
		harness.expectFalse(producer.canPublish(Direction::Output, 0u),
			"wrapped sequence 0 cannot reuse the slot still owned by sequence 0xfffffffe");
		consumer.release(first);
		harness.expect(producer.canPublish(Direction::Output, 0u), "wrapped sequence 0 is publishable after its slot is released");
		producer.publish(Direction::Output, 0u);

		harness.require(consumer.acquire(second, 0), "the consumer acquires sequence 0xffffffff");
		harness.expectEqual(second.sequence, 0xffffffffu, "sequence 0xffffffff remains in order");
		harness.expectFalse(producer.canPublish(Direction::Output, 1u),
			"wrapped sequence 1 cannot reuse the slot still owned by sequence 0xffffffff");
		consumer.release(second);
		harness.expect(producer.canPublish(Direction::Output, 1u), "wrapped sequence 1 is publishable after its slot is released");
		producer.publish(Direction::Output, 1u);

		harness.require(consumer.acquire(third, 0), "the consumer acquires wrapped sequence 0");
		harness.expectEqual(third.sequence, 0u, "wrapped sequence 0 remains in order");
		consumer.release(third);
		harness.require(consumer.acquire(fourth, 0), "the consumer acquires wrapped sequence 1");
		harness.expectEqual(fourth.sequence, 1u, "wrapped sequence 1 remains in order");
		consumer.release(fourth);
		harness.expect(producer.completed(Direction::Output, 1u), "completion comparison crosses the wrap");
		producer.close();
	}

	TEST_CASE(StreamRingTests, testPipelinedShape)
	{
		// The pipelined adapter publishes seq and then waits for seq - 1: the
		// wait is on an older sequence that is usually already complete.
		StreamFormat format = stereoFormat(64, 0);
		Region region(format);
		RingProducer producer(region.base(), format, 1, region.producerSync());
		ConsumerThread consumer(region);
		consumer.start();
		harness.require(producer.waitReady(5000) == RingState::Ready, "ready");
		const size_t samples = 2 * 64;
		bool allDone = true;
		for (uint32_t seq = 1; seq <= 50; seq++)
		{
			while (!producer.canPublish(Direction::Output, seq))
				std::this_thread::yield();
			fillSlot(producer.slot(Direction::Output, seq), samples, static_cast<double>(seq));
			producer.publish(Direction::Output, seq);
			if (seq > 1)
			{
				allDone = allDone && producer.wait(Direction::Output, seq - 1, 1000000) == RingWait::Done;
				allDone = allDone && slotIs(producer.slot(Direction::Output, seq - 1), samples, static_cast<double>(seq - 1), 0.5f);
			}
		}
		harness.expect(allDone, "every previous block was complete and processed by the time the next was published");
		// The adapter never waits for the block published last; the consumer
		// drops it when Closing arrives first. Wait for it here so the count
		// below does not depend on the consumer thread's scheduling.
		harness.expect(producer.wait(Direction::Output, 50, 1000000) == RingWait::Done, "the last block completes when asked for");
		producer.close();
		consumer.join();
		harness.expectEqual(consumer.served.load(), 50u, "all 50 blocks served");
	}
}
