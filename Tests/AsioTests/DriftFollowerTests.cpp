/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The drift follower and the capture queue together (#575): a recording
	device and a playback device on clocks a few hundred ppm apart, run in
	simulated time on this thread. No device, no thread, no sleeping. Frame n
	of the recording carries the value n, so every delivered period tells
	exactly which frames were dropped or repeated. Every case runs at eight
	phases of the recorder against the playback clock.
*/

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "asio/DriftFollower.h"
#include "asio/WasapiExclusiveTarget.h"
#include "../TestHarness.h"

namespace
{
	test::HarnessAccess harness;
	namespace wasapi = eapo::asio::wasapi;

	// When the first packet's first frame is recorded, in packet durations
	// after the first playback event.
	const double recorderPhases[] = {0.0, 0.05, 0.25, 0.37, 0.5, 0.75, 0.95, 0.999};

	struct Simulation
	{
		unsigned rate = 48000;
		unsigned periodFrames = 128;
		unsigned bridge = 1;
		unsigned statedPacketFrames = 128;  // what reset() is told
		unsigned packetFrames = 128;        // what the recorder delivers
		double ppm = 0.0;                   // positive: the recorder runs fast
		double seconds = 60.0;
		double phase = 0.37;
		bool packetTimes = true;
		size_t prefillFrames = 0;           // queued before the first packet
		size_t capacityFrames = 0;          // 0: what the target allocates (followerQueueFrames)
		// Packets the recorder hands over at once, all stamped with the
		// moment they arrived, as VB-Audio Cable A does (#575). 1: each
		// packet arrives when its last frame is recorded, stamped with its
		// first frame.
		unsigned packetsPerBurst = 1;
		// > 0: the recorder hands its complete packets over only at every
		// multiple of this many seconds after its start, as VB-Audio Cable A
		// does at its own cycle of about 16 ms whatever period it accepted.
		double handOverSeconds = 0.0;
		// The packet time is the moment the packet was read, as Cable A
		// stamps it, not its first frame.
		bool stampedAtRead = false;
	};

	struct Outcome
	{
		uint64_t settleCall = 0;        // the take that ended settling, counted from 1
		unsigned alignmentDrop = 0;     // what that take dropped
		uint64_t largeDrops = 0;        // takes that dropped more than one frame
		uint64_t largeDropCall = 0;     // the last of them
		uint64_t dropsAfter = 0;        // after settling: frames dropped
		uint64_t repeatsAfter = 0;      // after settling: frames repeated
		uint64_t heldAfter = 0;         // after settling: frames of held silence
		uint64_t underrunsAfter = 0;
		uint64_t lostAfter = 0;         // after settling: frames the queue discarded on overflow
		uint64_t steps[3] = {};         // after settling: taken value steps of 0, 1 and 2
		uint64_t otherSteps = 0;
		// The pre-roll: the first take that gave anything from the queue,
		// the value of its first taken frame, whether every frame before it
		// was silence, and what the taken ramp did from there to the end.
		uint64_t firstTakeCall = 0;
		int32_t firstTakenValue = -1;
		bool silentBeforeFirstTake = true;
		bool raisedAtFirstTake = false;
		uint64_t gapsFromFirstTake = 0;
		uint64_t repeatsFromFirstTake = 0;
		unsigned target = 0;
		bool raised = false;
		bool raisedTaken = false;       // what takeTargetRaised() answered at the end
		bool raisedAfterTaking = false;
	};

	Outcome simulate(const Simulation& s)
	{
		const unsigned devicePeriod = s.periodFrames * s.bridge;
		wasapi::DriftFollower follower;
		follower.reset(s.rate, s.periodFrames, devicePeriod, s.statedPacketFrames);
		wasapi::CaptureQueue queue;
		queue.reset(1, 4, s.capacityFrames != 0 ? s.capacityFrames : wasapi::followerQueueFrames(s.rate, devicePeriod));
		if (s.prefillFrames != 0)
		{
			// The frames before the recording's frame 0.
			std::vector<int32_t> prefill(s.prefillFrames);
			for (size_t i = 0; i < s.prefillFrames; i++)
				prefill[i] = static_cast<int32_t>(i) - static_cast<int32_t>(s.prefillFrames);
			queue.push(prefill.data(), prefill.size(), false);
		}

		std::vector<int32_t> packet(s.packetFrames);
		std::vector<int32_t> plane(s.periodFrames);
		void* const planes[1] = {plane.data()};
		// The timeline starts at 1 s: a first-frame time of 0 means "none".
		const double base = 1e9;
		const double eventNanos = static_cast<double>(devicePeriod) * 1e9 / s.rate;
		const double packetNanos = static_cast<double>(s.packetFrames) * 1e9 / (s.rate * (1.0 + s.ppm * 1e-6));
		const double start = base + s.phase * packetNanos;
		const uint64_t events = static_cast<uint64_t>(s.seconds * s.rate / devicePeriod);

		Outcome out;
		uint64_t nextPacket = 0;
		uint64_t call = 0;
		bool haveLast = false;
		int32_t last = 0;
		for (uint64_t k = 0; k < events; k++)
		{
			const double now = base + static_cast<double>(k) * eventNanos;
			const uint64_t nowNanos = static_cast<uint64_t>(std::llround(now));
			// Every packet whose burst is complete by now, handed to the
			// follower as one arrival, as the target's drainCapture does.
			wasapi::CaptureArrival arrival;
			for (;;)
			{
				const uint64_t burstEnd = (nextPacket / s.packetsPerBurst + 1) * s.packetsPerBurst;
				double burstArrival = start + static_cast<double>(burstEnd) * packetNanos;
				if (s.handOverSeconds > 0.0)
				{
					const double recorded = static_cast<double>(nextPacket + 1) * packetNanos;
					const double cycle = s.handOverSeconds * 1e9;
					burstArrival = start + std::ceil(recorded / cycle - 1e-9) * cycle;
				}
				if (burstArrival > now)
					break;
				const int64_t first = static_cast<int64_t>(nextPacket) * s.packetFrames;
				for (unsigned i = 0; i < s.packetFrames; i++)
					packet[i] = static_cast<int32_t>(first + i);
				const size_t before = queue.pendingFrames();
				queue.push(packet.data(), s.packetFrames, false);
				if (follower.settled())
					out.lostAfter += before + s.packetFrames - queue.pendingFrames();
				const double stamp = s.stampedAtRead ? now
					: (s.packetsPerBurst > 1 || s.handOverSeconds > 0.0 ? burstArrival : start + static_cast<double>(nextPacket) * packetNanos);
				const uint64_t firstNanos = s.packetTimes ? static_cast<uint64_t>(std::llround(stamp)) : 0;
				arrival.add(s.packetFrames, firstNanos);
				nextPacket++;
			}
			if (arrival.frames != 0)
				follower.packet(arrival.frames, arrival.firstFrameNanos, nowNanos);
			for (unsigned b = 0; b < s.bridge; b++)
			{
				const bool wasSettled = follower.settled();
				const wasapi::TakeAdjustment adjust = follower.beforeTake(queue.pendingFrames(), nowNanos);
				call++;
				if (!wasSettled && follower.settled())
				{
					out.settleCall = call;
					out.alignmentDrop = adjust.drop;
				}
				if (adjust.drop > 1)
				{
					out.largeDrops++;
					out.largeDropCall = call;
				}
				if (wasSettled)
				{
					out.dropsAfter += adjust.drop;
					out.repeatsAfter += adjust.repeat ? 1 : 0;
					out.heldAfter += adjust.hold;
				}
				const unsigned hold = adjust.hold < s.periodFrames ? adjust.hold : s.periodFrames;
				if (!queue.take(planes, s.periodFrames, adjust))
				{
					if (wasSettled)
						out.underrunsAfter++;
					continue;
				}
				for (unsigned i = 0; i < hold; i++)
					out.silentBeforeFirstTake = out.silentBeforeFirstTake && (out.firstTakeCall != 0 || plane[i] == 0);
				if (hold < s.periodFrames && out.firstTakeCall == 0)
				{
					out.firstTakeCall = call;
					out.firstTakenValue = plane[hold];
					out.raisedAtFirstTake = follower.targetRaised();
				}
				// Held frames are silence, not audio: the steps run over the
				// taken frames only.
				for (unsigned i = hold; i < s.periodFrames; i++)
				{
					if (haveLast)
					{
						const int64_t step = static_cast<int64_t>(plane[i]) - last;
						if (step == 0)
							out.repeatsFromFirstTake++;
						else if (step != 1)
							out.gapsFromFirstTake++;
						if (wasSettled && step >= 0 && step <= 2)
							out.steps[step]++;
						else if (wasSettled)
							out.otherSteps++;
					}
					last = plane[i];
					haveLast = true;
				}
			}
		}
		out.target = follower.targetFrames();
		out.raised = follower.targetRaised();
		out.raisedTaken = follower.takeTargetRaised();
		out.raisedAfterTaking = follower.targetRaised();
		return out;
	}

	std::string at(double phase, const char* what, uint64_t value)
	{
		return "phase " + std::to_string(phase) + ": " + what + " " + std::to_string(value);
	}

	std::string at(double phase, const char* what)
	{
		return "phase " + std::to_string(phase) + ": " + what;
	}

	// After settling the ramp moves by one frame per taken frame, except
	// where the follower asked for a drop (+2) or a repeat (0): no lump of
	// audio is lost to an overflowing queue and no adjustment goes astray.
	void expectRampFollowsTheAdjustments(double phase, const Outcome& out)
	{
		harness.expectEqual(out.otherSteps, 0ull, at(phase, "no lump of audio is lost after settling"));
		harness.expectEqual(out.steps[2], out.dropsAfter, at(phase, "each frame the follower drops is one +2 step"));
		harness.expectEqual(out.steps[0], out.repeatsAfter, at(phase, "each frame the follower repeats is one 0 step"));
	}

	TEST_CASE(DriftFollowerTests, testFollowerPreRollsSilenceUntilItsTarget)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.ppm = 0.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.require(out.firstTakeCall != 0, at(phase, "the queue is taken from after the pre-roll"));
			harness.expect(out.silentBeforeFirstTake, at(phase, "every frame before the first taken one is silence"));
			harness.expectEqual(out.firstTakenValue, 0, at(phase, "the first taken frame is the recording's frame 0"));
			harness.expectEqual(out.gapsFromFirstTake, 0ull, at(phase, "from the first taken frame on no frame is skipped"));
			harness.expectEqual(out.repeatsFromFirstTake, 0ull, at(phase, "from the first taken frame on no frame is repeated"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerKeepsAFastRecorderOnThePlaybackClock)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.ppm = 200.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expect(out.settleCall != 0, at(phase, "the follower settles"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			harness.expectEqual(out.steps[0], 0ull, at(phase, "a fast recorder never gets a frame repeated"));
			harness.expectEqual(out.otherSteps, 0ull, at(phase, "every other step is one frame or a single dropped frame"));
			// 200e-6 x 48000 x 59 = 566.4 frames.
			harness.expect(out.dropsAfter >= 510 && out.dropsAfter <= 625,
				at(phase, "the follower drops 510 to 625 frames over 59 s; dropped", out.dropsAfter));
			harness.expectEqual(out.steps[2], out.dropsAfter, at(phase, "each drop is one +2 step"));
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerKeepsASlowRecorderOnThePlaybackClock)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.ppm = -200.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			harness.expectEqual(out.steps[2], 0ull, at(phase, "a slow recorder never gets a frame dropped"));
			harness.expectEqual(out.otherSteps, 0ull, at(phase, "every other step is one frame or a single repeated frame"));
			harness.expect(out.repeatsAfter >= 510 && out.repeatsAfter <= 625,
				at(phase, "the follower repeats 510 to 625 frames over 59 s; repeated", out.repeatsAfter));
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerLeavesASharedClockAlone)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.ppm = 0.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expectEqual(out.dropsAfter, 0ull, at(phase, "nothing is dropped on one clock after the alignment"));
			harness.expectEqual(out.repeatsAfter, 0ull, at(phase, "nothing is repeated on one clock after the alignment"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerWorksWithoutPacketTimes)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.ppm = 200.0;
			s.packetTimes = false;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expect(out.settleCall != 0, at(phase, "the follower settles"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			harness.expect(out.dropsAfter >= 450 && out.dropsAfter <= 700,
				at(phase, "without packet times the follower drops 450 to 700 frames over 59 s; dropped", out.dropsAfter));
			expectRampFollowsTheAdjustments(phase, out);
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerRaisesItsTargetForCoarsePackets)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.statedPacketFrames = 128;
			s.packetFrames = 480;
			s.ppm = 100.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expect(out.settleCall != 0, at(phase, "the follower settles"));
			harness.expect(out.raisedAtFirstTake, at(phase, "the 480-frame packets raised the target before the pre-roll ended"));
			harness.expect(out.raised, at(phase, "the raised target is announced"));
			harness.expect(out.raisedTaken && !out.raisedAfterTaking, at(phase, "taking the announcement clears it"));
			// 128 + 480 + 240.
			harness.expectEqual(out.target, 848u, at(phase, "the raised target is one period, one packet and half a packet"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			expectRampFollowsTheAdjustments(phase, out);
		}

		wasapi::DriftFollower follower;
		follower.reset(48000, 128, 128, 128);
		harness.expectEqual(follower.targetFrames(), 320u, "the provisional target is one period, one packet and half a packet");
		harness.expectFalse(follower.takeTargetRaised(), "a fresh follower has nothing to announce");
	}

	// A recorder that delivers 10 ms packets against a 64-frame buffer: the
	// target (64 + 480 + 240 = 784 frames) must fit the queue the target
	// allocates, or the queue throws audio away to make room.
	TEST_CASE(DriftFollowerTests, testFollowerHasRoomForCoarsePackets)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.periodFrames = 64;
			s.statedPacketFrames = 64;
			s.packetFrames = 480;
			s.ppm = 100.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expect(out.settleCall != 0, at(phase, "the follower settles"));
			harness.expectEqual(out.lostAfter, 0ull, at(phase, "the queue discards nothing after settling"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			expectRampFollowsTheAdjustments(phase, out);
		}
		// At least a tenth of a second, and never less than eight device periods.
		harness.expectEqual(wasapi::followerQueueFrames(48000, 64), static_cast<size_t>(4800), "64-frame periods at 48 kHz queue a tenth of a second");
		harness.expectEqual(wasapi::followerQueueFrames(48000, 1024), static_cast<size_t>(8192), "1024-frame periods queue eight of them");
	}

	TEST_CASE(DriftFollowerTests, testFollowerServesABridgedPlaybackPeriod)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.periodFrames = 128;
			s.bridge = 2;
			s.statedPacketFrames = 256;
			s.packetFrames = 256;
			s.ppm = -150.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			// 150e-6 x 48000 x 59 = 424.8 frames, +-12%: 373.8 to 475.8.
			harness.expect(out.repeatsAfter >= 374 && out.repeatsAfter <= 475,
				at(phase, "the follower repeats 374 to 475 frames over 59 s; repeated", out.repeatsAfter));
		}
	}

	// A recorder that hands over three packets at once, all stamped with the
	// moment they arrived (VB-Audio Cable A, #575), 100 ppm fast.
	TEST_CASE(DriftFollowerTests, testFollowerFollowsARecorderThatDeliversInBursts)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.packetsPerBurst = 3;
			s.ppm = 100.0;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.expect(out.settleCall != 0, at(phase, "the follower settles"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			// 100e-6 x 48000 x 59 = 283.2 frames, +-15%: 240.7 to 325.7.
			const uint64_t corrections = out.dropsAfter + out.repeatsAfter;
			harness.expect(corrections >= 241 && corrections <= 325,
				at(phase, "the follower corrects 241 to 325 frames over 59 s; corrected", corrections));
			expectRampFollowsTheAdjustments(phase, out);
		}
	}

	// What VB-Audio Cable A did on the maintainer's PC (#575): opened at its
	// default period of 480 frames, it hands over its complete packets only
	// at its own cycle of about 16 ms, one or two at a time, each stamped
	// with the moment it was read. The two cables were about 120 ppm apart.
	// The level then wobbles with where in an event a packet arrived, which
	// the follower must not take for drift: it corrects what the drift asks,
	// 120e-6 x 48000 x 59 = 340 frames, at most twice that, not thousands.
	TEST_CASE(DriftFollowerTests, testFollowerFollowsARecorderThatHandsOverAtItsOwnCycle)
	{
		const double cycles[] = {0.0154, 0.0158, 0.0160};
		for (double cycle : cycles)
		{
			for (double phase : recorderPhases)
			{
				for (unsigned bridge : {1u, 4u})
				{
					Simulation s;
					s.periodFrames = 256 / bridge;
					s.bridge = bridge;
					s.statedPacketFrames = 480;
					s.packetFrames = 480;
					s.ppm = 120.0;
					s.handOverSeconds = cycle;
					s.stampedAtRead = true;
					s.phase = phase;
					const Outcome out = simulate(s);
					const std::string where = "cycle " + std::to_string(cycle) + ", " + std::to_string(s.periodFrames) + " frames, ";
					harness.expect(out.settleCall != 0, at(phase, (where + "the follower settles").c_str()));
					harness.expectEqual(out.underrunsAfter, 0ull, at(phase, (where + "the input never runs dry after settling").c_str()));
					harness.expectEqual(out.lostAfter, 0ull, at(phase, (where + "the queue discards nothing after settling").c_str()));
					const uint64_t corrections = out.dropsAfter + out.repeatsAfter;
					harness.expect(corrections <= 680,
						at(phase, (where + "the follower corrects at most 680 frames over 59 s; corrected").c_str(), corrections));
				}
			}
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerAlignsAnOverfullStartOnce)
	{
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.ppm = 0.0;
			s.prefillFrames = 2000;
			// Room for the 2000 frames and what arrives while the follower settles.
			s.capacityFrames = 4096;
			s.phase = phase;
			const Outcome out = simulate(s);
			harness.require(out.settleCall != 0, at(phase, "the follower settles"));
			harness.expectEqual(out.largeDrops, 1ull, at(phase, "exactly one take drops more than one frame"));
			harness.expectEqual(out.largeDropCall, out.settleCall, at(phase, "that drop is the take that ends settling"));
			harness.expect(out.alignmentDrop > 1, at(phase, "the alignment drops more than one frame; dropped", out.alignmentDrop));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after the alignment"));
			expectRampFollowsTheAdjustments(phase, out);
		}
	}

	// A level that sinks while the follower settles is brought back by held
	// silence at the end of settling, a period at most per take. Without
	// packet times the level is the queue's own count.
	TEST_CASE(DriftFollowerTests, testFollowerHoldsADeficitAtTheEndOfSettling)
	{
		wasapi::DriftFollower follower;
		follower.reset(48000, 128, 128, 128);
		const uint64_t now = 1000000000ull;
		follower.packet(128, 0, now);
		const wasapi::TakeAdjustment first = follower.beforeTake(400, now);
		harness.expectEqual(first.hold, 0u, "a queue past the target ends the pre-roll at once");
		// 374 more settling takes at 100 frames: the mean is (400 + 374 x 100) / 375 = 100.8,
		// 219.2 below the target of 320.
		wasapi::TakeAdjustment last;
		for (int i = 0; i < 374; i++)
			last = follower.beforeTake(100, now);
		harness.require(follower.settled(), "the 375th take ends settling");
		harness.expectEqual(last.hold, 128u, "the end of settling holds a whole period of the deficit");
		const wasapi::TakeAdjustment rest = follower.beforeTake(100, now);
		harness.expectEqual(rest.hold, 91u, "the next take holds the rest of the 219 frames");
		harness.expectEqual(follower.heldFrames(), 219ull, "the held silence is counted");
		harness.expectEqual(follower.droppedFrames(), 0ull, "nothing was dropped");
		follower.reset(48000, 128, 128, 128);
		harness.expectEqual(follower.heldFrames(), 0ull, "reset clears the held count");
	}

	TEST_CASE(DriftFollowerTests, testCaptureQueueTakeHoldsDropsRepeatsAndKeepsAShortQueue)
	{
		// Twelve frames of two 16-bit channels: frame f is 1f 00 | 2f 01.
		const unsigned char frames[] = {
			0x10, 0x00, 0x20, 0x01, 0x11, 0x00, 0x21, 0x01, 0x12, 0x00, 0x22, 0x01,
			0x13, 0x00, 0x23, 0x01, 0x14, 0x00, 0x24, 0x01, 0x15, 0x00, 0x25, 0x01,
			0x16, 0x00, 0x26, 0x01, 0x17, 0x00, 0x27, 0x01, 0x18, 0x00, 0x28, 0x01,
			0x19, 0x00, 0x29, 0x01, 0x1a, 0x00, 0x2a, 0x01, 0x1b, 0x00, 0x2b, 0x01,
		};
		wasapi::CaptureQueue queue;
		queue.reset(2, 2, 16);
		queue.push(frames, 12, false);
		unsigned char left[8] = {};
		unsigned char right[8] = {};
		void* const planes[2] = {left, right};

		wasapi::TakeAdjustment drop3;
		drop3.drop = 3;
		harness.require(queue.take(planes, 4, drop3), "a drop of three with a period still covered succeeds");
		const unsigned char droppedLeft[] = {0x13, 0x00, 0x14, 0x00, 0x15, 0x00, 0x16, 0x00};
		const unsigned char droppedRight[] = {0x23, 0x01, 0x24, 0x01, 0x25, 0x01, 0x26, 0x01};
		harness.expect(std::memcmp(left, droppedLeft, 8) == 0 && std::memcmp(right, droppedRight, 8) == 0,
			"a drop of 3 discards frames 0 to 2 and delivers frames 3 to 6");
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(5), "seven frames left the queue");

		wasapi::TakeAdjustment repeat;
		repeat.repeat = true;
		harness.require(queue.take(planes, 4, repeat), "a repeat with three frames to take succeeds");
		const unsigned char repeatedLeft[] = {0x17, 0x00, 0x18, 0x00, 0x19, 0x00, 0x19, 0x00};
		const unsigned char repeatedRight[] = {0x27, 0x01, 0x28, 0x01, 0x29, 0x01, 0x29, 0x01};
		harness.expect(std::memcmp(left, repeatedLeft, 8) == 0 && std::memcmp(right, repeatedRight, 8) == 0,
			"a repeat delivers frames 7 to 9 and frame 9 again");
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(2), "three frames left the queue");

		harness.expectFalse(queue.take(planes, 4, wasapi::TakeAdjustment{}), "two frames do not cover a period of four");
		const unsigned char silence[8] = {};
		harness.expect(std::memcmp(left, silence, 8) == 0 && std::memcmp(right, silence, 8) == 0,
			"a short queue zero-fills the period");
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(2), "a short queue keeps its frames");
		harness.expectEqual(queue.underruns(), 1ull, "a short queue counts an underrun");

		wasapi::TakeAdjustment hold2;
		hold2.hold = 2;
		harness.require(queue.take(planes, 4, hold2), "two held frames and the two kept ones cover a period of four");
		const unsigned char heldLeft[] = {0x00, 0x00, 0x00, 0x00, 0x1a, 0x00, 0x1b, 0x00};
		const unsigned char heldRight[] = {0x00, 0x00, 0x00, 0x00, 0x2a, 0x01, 0x2b, 0x01};
		harness.expect(std::memcmp(left, heldLeft, 8) == 0 && std::memcmp(right, heldRight, 8) == 0,
			"a hold of 2 gives two frames of silence, then frames 10 and 11");
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(0), "the held period took only two frames");

		wasapi::TakeAdjustment holdAll;
		holdAll.hold = 4;
		std::memset(left, 0x55, sizeof(left));
		harness.require(queue.take(planes, 4, holdAll), "a period that is all hold succeeds on an empty queue");
		harness.expect(std::memcmp(left, silence, 8) == 0, "a period that is all hold is silence");
		harness.expectEqual(queue.underruns(), 1ull, "a period that is all hold is not an underrun");

		// A drop never uncovers the period: with six frames queued and a
		// period of four, a drop of five removes two.
		queue.push(frames, 6, false);
		wasapi::TakeAdjustment drop5;
		drop5.drop = 5;
		harness.require(queue.take(planes, 4, drop5), "a drop larger than the spare frames still delivers the period");
		const unsigned char clampedLeft[] = {0x12, 0x00, 0x13, 0x00, 0x14, 0x00, 0x15, 0x00};
		harness.expect(std::memcmp(left, clampedLeft, 8) == 0, "the drop stops where the period begins");
		harness.expectEqual(queue.pendingFrames(), static_cast<size_t>(0), "the queue is empty");
	}
}
