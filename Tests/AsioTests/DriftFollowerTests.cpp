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

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <random>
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
		bool deviceClocks = false;          // also supply correlated playback and recording positions
		unsigned outputLead = 0;
		unsigned tickNanos = 0;             // shared timer cadence instead of the nominal periods
		double eventJitterSeconds = 0.0;
		unsigned seed = 658;
		bool fingerprint = false;
		size_t prefillFrames = 0;           // queued before the first packet
		size_t capacityFrames = 0;          // 0: what the target allocates (followerQueueFrames)
		// Packets the recorder hands over at once, all stamped with the
		// moment they arrived, as VB-Audio Cable A does (#575). 1: each
		// packet arrives when its last frame is recorded, stamped with its
		// first frame.
		unsigned packetsPerBurst = 1;
		bool initialBurst = false;
		// > 0: the recorder hands its complete packets over only at every
		// multiple of this many seconds after its start, as VB-Audio Cable A
		// does at its own cycle of about 16 ms whatever period it accepted.
		double handOverSeconds = 0.0;
		// The packet time is the moment the packet was read, as Cable A
		// stamps it, not its first frame.
		bool stampedAtRead = false;
		// > 0: the stream thread is not run for stallSeconds from the first
		// playback event at or after stallAtSeconds (#658). The playback
		// events of that time never come, so the playback clock loses it;
		// the recorder goes on, and what it recorded waits for the event
		// that ends the stall and comes as one drain.
		double stallAtSeconds = 0.0;
		double stallSeconds = 0.0;
		// > 0: the packet the recorder would hand over first at or after
		// this time never comes.
		double losePacketAtSeconds = 0.0;
		// The stalled event only comes late: the events after it are on
		// their periods again and the playback clock lost nothing.
		bool stallLosesNothing = false;
		// The follower's start, as an earlier run of the same stream left it.
		wasapi::DriftFollower::Start start;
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
		uint64_t underruns = 0;
		uint64_t corrections = 0;
		uint64_t lostAfter = 0;         // after settling: frames the queue discarded on overflow
		uint64_t steps[3] = {};         // after settling: taken value steps of 0, 1 and 2
		uint64_t otherSteps = 0;
		// After a stall: frames dropped and repeated in takes of at most one
		// frame, the takes that dropped more, the time from the end of the
		// stall to the last adjustment of either kind, and the frames the
		// queue discarded on overflow.
		uint64_t singleDropsAfterStall = 0;
		uint64_t singleRepeatsAfterStall = 0;
		uint64_t largeDropsAfterStall = 0;
		uint64_t droppedAfterStall = 0;
		uint64_t heldAfterStall = 0;
		double lastAdjustmentAfterStallSeconds = 0.0;
		uint64_t lostAfterStall = 0;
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
		wasapi::DriftFollower::Start learned;
		uint64_t hash = 14695981039346656037ull;
		bool discardedOnFirstSlot = false;
		double firstAge = 0.0;
		double landingError = 0.0;
		double earlyPeak = 0.0;
		double latePeak = 0.0;
		double recoveredPeak = 0.0;
		uint64_t periodsMeasured = 0;
		uint64_t periodsRecovered = 0;
	};

	Outcome simulate(const Simulation& s)
	{
		const unsigned devicePeriod = s.periodFrames * s.bridge;
		wasapi::DriftFollower follower;
		follower.reset(s.rate, s.periodFrames, devicePeriod, s.statedPacketFrames, s.start);
		wasapi::CaptureQueue queue;
		queue.reset(1, 4, s.capacityFrames != 0 ? s.capacityFrames : wasapi::followerQueueFrames(s.rate, devicePeriod));
		if (s.deviceClocks)
			harness.require(queue.prepareResampling(ASIOSTInt32LSB, s.periodFrames), "the simulator uses the target's PCM codec");
		std::mt19937 random(s.seed);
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
		const double eventNanos = s.tickNanos ? s.tickNanos : static_cast<double>(devicePeriod) * 1e9 / s.rate;
		const double packetNanos = s.tickNanos ? s.tickNanos : static_cast<double>(s.packetFrames) * 1e9 / (s.rate * (1.0 + s.ppm * 1e-6));
		const double start = base + s.phase * packetNanos;
		const uint64_t events = static_cast<uint64_t>(s.seconds * s.rate / devicePeriod);

		Outcome out;
		uint64_t nextPacket = 0;
		uint64_t call = 0;
		bool haveLast = false;
		int32_t last = 0;
		double stalledNanos = 0.0;
		double stallEnd = 0.0;
		for (uint64_t k = 0; k < events; k++)
		{
			double now = base + static_cast<double>(k) * eventNanos + stalledNanos;
			bool endsStall = false;
			if (s.stallSeconds > 0.0 && stalledNanos == 0.0 && now >= base + s.stallAtSeconds * 1e9)
			{
				stalledNanos = s.stallSeconds * 1e9;
				now += stalledNanos;
				stallEnd = now;
				endsStall = true;
				if (s.stallLosesNothing)
					stalledNanos = 1.0;   // nothing to speak of, and not taken for "no stall yet"
			}
			const double boundary = now;
			const double jitter = s.eventJitterSeconds > 0.0 ? s.eventJitterSeconds * (static_cast<double>(random()) / random.max()) : 0.0;
			now += jitter * 1e9;
			const uint64_t nowNanos = static_cast<uint64_t>(std::llround(now));
			if (s.deviceClocks)
			{
				// The device observation moves with the wake, but the time of
				// frame k * devicePeriod does not.
				const uint64_t extra = static_cast<uint64_t>(jitter * s.rate);
				const double stamp = boundary + static_cast<double>(extra) * 1e9 / s.rate;
				follower.playbackClock(k * devicePeriod + extra, static_cast<uint64_t>(std::llround(stamp)), k * devicePeriod + s.outputLead, s.outputLead);
			}
			// Every packet whose burst is complete by now. The target reads
			// the recorder at the recorder's own events (#658), so each
			// hand-over is one arrival, taken when it came: a recorder that
			// delivers packet by packet is seen packet by packet however long
			// the playback period is, and a burst comes as one drain of
			// several packets.
			for (;;)
			{
				const auto arrivalOf = [&](uint64_t index)
				{
					const uint64_t burstEnd = s.initialBurst && index < 3 ? 3 : (index / s.packetsPerBurst + 1) * s.packetsPerBurst;
					double burstArrival = start + static_cast<double>(burstEnd) * packetNanos;
					if (s.handOverSeconds > 0.0)
					{
						const double recorded = static_cast<double>(index + 1) * packetNanos;
						const double cycle = s.handOverSeconds * 1e9;
						burstArrival = start + std::ceil(recorded / cycle - 1e-9) * cycle;
					}
					return burstArrival;
				};
				const double burstArrival = arrivalOf(nextPacket);
				if (burstArrival > now)
					break;
				wasapi::CaptureArrival arrival;
				// What waited through a stall is read in one drain.
				if (s.losePacketAtSeconds > 0.0 && stallEnd == 0.0 && burstArrival >= base + s.losePacketAtSeconds * 1e9)
				{
					stallEnd = now;
					nextPacket++;
					continue;
				}
				while (endsStall ? arrivalOf(nextPacket) <= now : arrivalOf(nextPacket) == burstArrival)
				{
					const int64_t first = static_cast<int64_t>(nextPacket) * s.packetFrames;
					for (unsigned i = 0; i < s.packetFrames; i++)
						packet[i] = static_cast<int32_t>(first + i);
					const size_t before = queue.pendingFrames();
					queue.push(packet.data(), s.packetFrames, false);
					if (follower.settled())
						out.lostAfter += before + s.packetFrames - queue.pendingFrames();
					if (stallEnd != 0.0)
						out.lostAfterStall += before + s.packetFrames - queue.pendingFrames();
					const double stamp = s.stampedAtRead || s.packetsPerBurst > 1 || s.handOverSeconds > 0.0
						? burstArrival : start + static_cast<double>(nextPacket) * packetNanos;
					const uint64_t firstNanos = s.packetTimes ? static_cast<uint64_t>(std::llround(stamp)) : 0;
					arrival.add(s.packetFrames, firstNanos);
					if (s.deviceClocks)
						follower.recorderClock(static_cast<uint64_t>(first), firstNanos, s.packetFrames);
					nextPacket++;
				}
				follower.packet(arrival.frames, arrival.firstFrameNanos, static_cast<uint64_t>(std::llround(endsStall ? now : burstArrival)),
					arrival.largestPacketFrames);
			}
			for (unsigned b = 0; b < s.bridge; b++)
			{
				const bool wasSettled = follower.settled();
				const wasapi::TakeAdjustment adjust = follower.beforeTake(queue.pendingFrames(), nowNanos);
				call++;
				if (adjust.discardQueue)
					out.discardedOnFirstSlot = b == 0;
				if (!wasSettled && follower.settled())
				{
					out.settleCall = call;
					out.alignmentDrop = adjust.drop;
					out.heldAfter += adjust.hold;   // the alignment's first period of silence
				}
				if (adjust.drop > 1)
				{
					out.largeDrops++;
					out.largeDropCall = call;
				}
				if (stallEnd != 0.0)
				{
					if (adjust.drop > 1)
						out.largeDropsAfterStall++;
					else
						out.singleDropsAfterStall += adjust.drop;
					out.singleRepeatsAfterStall += adjust.repeat ? 1 : 0;
					out.droppedAfterStall += adjust.drop;
					out.heldAfterStall += adjust.hold;
					if (adjust.drop != 0 || adjust.repeat || adjust.hold != 0)
						out.lastAdjustmentAfterStallSeconds = (now - stallEnd) / 1e9;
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
					out.underruns++;
					if (wasSettled)
						out.underrunsAfter++;
					continue;
				}
				if (s.fingerprint)
					for (int32_t value : plane)
						out.hash = (out.hash ^ static_cast<uint32_t>(value)) * 1099511628211ull;
				if (s.deviceClocks && hold == 0)
				{
					const double play = boundary + static_cast<double>(b * s.periodFrames) * 1e9 / s.rate;
					const double record = start + plane[0] * packetNanos / s.packetFrames;
					const double delay = (play - record) * s.rate / 1e9;
					const double error = std::abs(delay - follower.targetFrames() - wasapi::DriftResampler::delayFrames);
					if (out.periodsMeasured++ == 0)
						out.landingError = error;
					if ((call - out.settleCall) * s.periodFrames < 10ull * s.rate)
						out.earlyPeak = std::max(out.earlyPeak, error);
					else
						out.latePeak = std::max(out.latePeak, error);
					if (stallEnd != 0 && play >= stallEnd + 1e9)
					{
						out.periodsRecovered++;
						out.recoveredPeak = std::max(out.recoveredPeak, error);
					}
				}
				for (unsigned i = 0; i < hold; i++)
					out.silentBeforeFirstTake = out.silentBeforeFirstTake && (out.firstTakeCall != 0 || plane[i] == 0);
				if (hold < s.periodFrames && out.firstTakeCall == 0)
				{
					out.firstTakeCall = call;
					out.firstTakenValue = plane[hold];
					out.firstAge = (boundary - start) * s.rate / 1e9 + b * s.periodFrames + hold - plane[hold] / (1.0 + s.ppm * 1e-6);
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
		out.corrections = follower.droppedFrames() + follower.repeatedFrames();
		out.learned = s.start;
		out.learned.arrivalFrames = follower.largestArrivalFrames();
		out.learned.lateFrames = follower.latestEventFrames();
		follower.saveRatio(out.learned);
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
			// 128 + 480 + 240, and where the start settled around it (#658).
			harness.expect(out.target >= 840 && out.target <= 856,
				at(phase, "the raised target is one period, one packet and half a packet, within 8 frames; target", out.target));
			harness.expectEqual(out.underrunsAfter, 0ull, at(phase, "the input never runs dry after settling"));
			expectRampFollowsTheAdjustments(phase, out);
		}

		wasapi::DriftFollower follower;
		follower.reset(48000, 128, 128, 128);
		// 128 + 128 + (96 + 24 + 32): an event 2 ms late, its band and a quarter packet.
		harness.expectEqual(follower.targetFrames(), 408u, "the provisional target is one period, one packet and the margin for a late event");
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

	TEST_CASE(DriftFollowerTests, testSharedTicksWithRegularAndBurstyCapture)
	{
	Simulation s;
	s.periodFrames = s.packetFrames = s.statedPacketFrames = 256;
	s.seconds = 3.2;
	for (unsigned ticks : {0u, 5000000u})
	{
			s.tickNanos = ticks;
			for (unsigned burst : {1u, 3u})
			{
				s.packetsPerBurst = burst;
				for (double phase : recorderPhases)
				{
					s.phase = phase;
					const Outcome out = simulate(s);
					harness.expect(out.settleCall > 0 && out.settleCall <= (burst == 1 ? 560u : 600u), at(phase, "shared ticks settle in the recorded run"));
					harness.expectEqual(out.underruns, 0ull, at(phase, "shared ticks never exhaust the capture queue"));
					harness.expect(out.corrections < 50, at(phase, "synchronous capture corrects fewer than 50 frames; corrected", out.corrections));
				}
			}
	}

	// The timer counts every tick for capture, but its auto-reset event
	// coalesces playback signals if the stream thread is not scheduled.
	s.phase = 0;
	s.stallAtSeconds = 1.6;
	s.stallSeconds = 0.015;
	const Outcome stalled = simulate(s);
	harness.expectEqual(stalled.largeDropsAfterStall, 1ull, "three missed ticks require one alignment");
	harness.expect(stalled.droppedAfterStall > 768 - 128 && stalled.droppedAfterStall < 768 + 128,
			"the alignment accounts for the three unplayed packets within half a packet");
	harness.expectEqual(stalled.singleDropsAfterStall + stalled.singleRepeatsAfterStall, 0ull, "the gap is not treated as drift");
	}

	TEST_CASE(DriftFollowerTests, testBufferedBridgeAgeAndLearnedBurst)
	{
	Simulation s;
	s.deviceClocks = true;
	s.start.reserveFrames = 2400;
	s.bridge = 2;
	s.outputLead = s.packetFrames = s.statedPacketFrames = 256;
	s.seconds = 32.0 * 256 / s.rate;
	s.phase = 0;
	const Outcome ramp = simulate(s);
	harness.expect(ramp.settleCall > 0 && ramp.settleCall <= 64 && ramp.periodsMeasured >= 32, "both bridge slots deliver the ramp after landing");
	harness.expect(ramp.earlyPeak <= 1.0, "the silent prime does not add input latency to either slot");

	s.bridge = 1;
	s.periodFrames = 256;
	s.packetsPerBurst = 3;
	s.seconds = 48.0 * 256 / s.rate;
	const Outcome burst = simulate(s);
	harness.expect(burst.settleCall > 0 && burst.settleCall <= 48, "the buffered burst lands within 48 switches");
	wasapi::DriftFollower next;
	auto learned = burst.learned;
	learned.reserveFrames = 0;
	next.reset(48000, 256, 256, 256, learned);
	harness.expectEqual(next.largestArrivalFrames(), 768u, "a plain run recalls the three-packet burst");
	next.reset(48000, 256, 256, 256, burst.learned);
	harness.expectEqual(next.targetFrames(), 3096u, "a buffered run recalls its actual delay rather than adding the burst twice");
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
		const wasapi::TakeAdjustment first = follower.beforeTake(500, now);
		harness.expectEqual(first.hold, 0u, "a queue past the target ends the pre-roll at once");
		// 374 more settling takes at 100 frames: the mean is (500 + 374 x 100) / 375 = 101.1,
		// 306.9 below the target of 408 and short of a period and a packet.
		wasapi::TakeAdjustment last;
		for (int i = 0; i < 374; i++)
			last = follower.beforeTake(100, now);
		harness.require(follower.settled(), "the 375th take ends settling");
		harness.expectEqual(last.hold, 128u, "the end of settling holds a whole period of the deficit");
		const wasapi::TakeAdjustment second = follower.beforeTake(100, now);
		harness.expectEqual(second.hold, 128u, "the next take holds another period");
		const wasapi::TakeAdjustment rest = follower.beforeTake(100, now);
		harness.expectEqual(rest.hold, 51u, "the third holds the rest of the 307 frames");
		harness.expectEqual(follower.heldFrames(), 307ull, "the held silence is counted");
		harness.expectEqual(follower.droppedFrames(), 0ull, "nothing was dropped");
		follower.reset(48000, 128, 128, 128);
		harness.expectEqual(follower.heldFrames(), 0ull, "reset clears the held count");
	}

	// A measurement over two devices (#658): 96 kHz, a 1024-frame buffer and
	// a microphone that delivers 960-frame packets, 19 ppm slow. Two packets
	// come in every fifteenth playback interval, each read when it came:
	// the target stays a period and a packet and a half (1024 + 960 + 480),
	// nothing is held or dropped at the end of settling, and the drift,
	// 19e-6 x 96000 x 29 = 53 frames, stays inside the band of 60 or just
	// leaves it: a few repeated frames at most.
	// Read only at the playback events, the two packets were one arrival:
	// the target rose to 3904 a second after the start and 1441 frames of
	// silence went into the sweep.
	TEST_CASE(DriftFollowerTests, testFollowerKeepsAPacketTheArrivalUnderLongPlaybackPeriods)
	{
		for (unsigned periodFrames : {1024u, 2048u})
		{
			for (double phase : recorderPhases)
			{
				Simulation s;
				s.rate = 96000;
				s.periodFrames = periodFrames;
				s.statedPacketFrames = 960;
				s.packetFrames = 960;
				s.ppm = -19.0;
				s.seconds = 30.0;
				s.phase = phase;
				const Outcome out = simulate(s);
				const std::string where = std::to_string(periodFrames) + " frames, ";
				const unsigned target = periodFrames + 960 + 480;
				harness.require(out.settleCall != 0, at(phase, (where + "the follower settles").c_str()));
				harness.expect(out.target + 240 >= target && out.target <= target + 240,
					at(phase, (where + "the target stays a period and a packet and a half; target").c_str(), out.target));
				harness.expectFalse(out.raised, at(phase, (where + "nothing is announced to the host").c_str()));
				harness.expectEqual(out.alignmentDrop, 0u, at(phase, (where + "the end of settling drops nothing").c_str()));
				harness.expectEqual(out.heldAfter, 0ull, at(phase, (where + "no silence is held after settling").c_str()));
				harness.expectEqual(out.underrunsAfter, 0ull, at(phase, (where + "the input never runs dry after settling").c_str()));
				harness.expectEqual(out.steps[2], 0ull, at(phase, (where + "a slow recorder never gets a frame dropped").c_str()));
				harness.expect(out.repeatsAfter <= 80, at(phase, (where + "the follower repeats at most 80 frames over 29 s; repeated").c_str(), out.repeatsAfter));
				expectRampFollowsTheAdjustments(phase, out);
			}
		}
	}

	// A start that settles off its target but safely is left where it is
	// (#658). Repaired, 92 frames went one a period: at 1024-frame periods
	// that is an input a thousandth off the output clock for as many periods.
	TEST_CASE(DriftFollowerTests, testFollowerKeepsAStartThatSettledOffItsTarget)
	{
		const uint64_t now = 1000000000ull;
		for (size_t level : {500u, 300u})
		{
			wasapi::DriftFollower follower;
			follower.reset(48000, 128, 128, 128);
			follower.packet(128, 0, now);
			// The first take, past the target of 408, ends the pre-roll at
			// once; the settling second then stays 92 above it or 108 below,
			// which still leaves a quarter packet over a period and a packet.
			wasapi::TakeAdjustment adjust = follower.beforeTake(500, now);
			harness.expectEqual(adjust.hold, 0u, "a queue past the target ends the pre-roll at once");
			for (int i = 0; i < 374; i++)
				adjust = follower.beforeTake(level, now);
			harness.require(follower.settled(), "the 375th take ends settling");
			harness.expectEqual(adjust.hold, 0u, "a start that keeps a quarter packet of margin holds no silence");
			harness.expectEqual(adjust.drop, 0u, "a start within a packet above the target drops nothing");
			harness.expect(follower.targetFrames() + 1 >= level && follower.targetFrames() <= level + 1,
				"the level the start settled at is the target; target " + std::to_string(follower.targetFrames()));
			for (int i = 0; i < 2000; i++)
			{
				adjust = follower.beforeTake(level, now);
				harness.require(adjust.hold == 0 && adjust.drop == 0 && !adjust.repeat, "a level that stays where it settled is never corrected");
			}
			harness.expectEqual(follower.droppedFrames() + follower.repeatedFrames() + follower.heldFrames(), 0ull, "nothing was corrected");
			// 92 above the provisional target is past a quarter packet, and
			// the host hears about the longer input latency; a lower level is
			// not announced.
			harness.expectEqual(follower.takeTargetRaised(), level == 500u, "only the clearly higher level is announced");
		}
	}

	// What one run learned starts the next (#658): a recorder that hands over
	// three packets at once teaches the follower that during its first
	// second, and the second start's pre-roll already aims there.
	TEST_CASE(DriftFollowerTests, testFollowerStartsOnWhatAnEarlierRunLearned)
	{
		wasapi::DriftFollower follower;
		follower.reset(48000, 128, 128, 128);
		const uint64_t now = 1000000000ull;
		follower.packet(384, now, now);   // timed by its arrival: one arrival of 384 frames
		harness.expectEqual(follower.largestArrivalFrames(), 384u, "a drain timed by its arrival is one arrival");
		follower.beforeTake(384, now);
		// 128 + 384 + (96 + 24 + 96).
		harness.expectEqual(follower.targetFrames(), 728u, "the target is one period, one arrival and the margin");

		wasapi::DriftFollower next;
		wasapi::DriftFollower::Start learned;
		learned.arrivalFrames = follower.largestArrivalFrames();
		learned.lateFrames = follower.latestEventFrames();
		next.reset(48000, 128, 128, 128, learned);
		harness.expectEqual(next.targetFrames(), 728u, "the next start begins on the learned target");
		harness.expectFalse(next.targetRaised(), "and has nothing to announce");

		// A recorder read packet by packet keeps its packet as the arrival,
		// however many of them come between two playback events.
		wasapi::DriftFollower steady;
		steady.reset(48000, 128, 128, 128);
		for (uint64_t i = 0; i < 3; i++)
			steady.packet(128, now + i * 2666667ull, now + (i + 1) * 2666667ull, 128);
		steady.beforeTake(384, now + 8000000ull);
		harness.expectEqual(steady.largestArrivalFrames(), 128u, "three packets read one by one are three arrivals");

		// One drain of two packets marks a recorder that hands over in
		// bursts, and everything it delivers between two playback events is
		// one arrival from then on.
		wasapi::DriftFollower bursty;
		bursty.reset(48000, 128, 128, 128);
		bursty.beforeTake(0, now);
		bursty.packet(256, now + 1000000ull, now + 1000000ull, 128);
		bursty.packet(256, now + 2000000ull, now + 2000000ull, 128);
		bursty.beforeTake(512, now + 2666667ull);
		harness.expectEqual(bursty.largestArrivalFrames(), 512u, "two bursts between two playback events are one arrival of 512 frames");

		// What one stalled second taught must stay reachable: the target
		// never passes what the queue can hold.
		wasapi::DriftFollower limitedFollower;
		wasapi::DriftFollower::Start stalled;
		stalled.arrivalFrames = 2400;
		stalled.lateFrames = 2144;
		stalled.targetLimitFrames = 4544;
		limitedFollower.reset(48000, 256, 256, 480, stalled);
		harness.expectEqual(limitedFollower.targetFrames(), 4544u, "a learned target is held to what the queue can hold");
		limitedFollower.packet(480, 0, now);
		limitedFollower.beforeTake(4600, now);
		harness.expectEqual(limitedFollower.targetFrames(), 4544u, "and the pre-roll does not raise it past that");
	}

	// Playback events that come off their period (#658): one that wakes late
	// finds more in the queue and the punctual one after it less, so the
	// margin above a period and a packet covers the latest of them, and the
	// average may stray a quarter of it before a frame is corrected. Every
	// start expects 2 ms; a later event is learned.
	TEST_CASE(DriftFollowerTests, testFollowerKeepsAMarginForLateEvents)
	{
		wasapi::DriftFollower follower;
		follower.reset(48000, 128, 128, 480);
		// 128 + 480 + 240: half a packet covers an event 2 ms late (96 + 24 + 120).
		harness.expectEqual(follower.targetFrames(), 848u, "half a 480-frame packet covers an event 2 ms late");
		// 128 frames are 2666667 ns; every eighth event comes 4 ms (192 frames) after its time.
		uint64_t now = 1000000000ull;
		follower.packet(480, 0, now);
		follower.beforeTake(1200, now);
		for (int i = 0; i < 374; i++)
		{
			now += i % 8 == 0 ? 6666667ull : 2666667ull;
			follower.packet(480, 0, now);
			follower.beforeTake(1200, now);
		}
		harness.require(follower.settled(), "the 375th take ends settling");
		harness.expectEqual(follower.latestEventFrames(), 192u, "an event 4 ms off its period is 192 frames late");
		harness.expectEqual(follower.heldFrames() + follower.droppedFrames(), 0ull, "a level with that margin is left where it settled");

		// 128 + 480 + (192 + 48 + 120): the late event, its band and a quarter packet.
		wasapi::DriftFollower next;
		wasapi::DriftFollower::Start learned;
		learned.arrivalFrames = follower.largestArrivalFrames();
		learned.lateFrames = follower.latestEventFrames();
		next.reset(48000, 128, 128, 480, learned);
		harness.expectEqual(next.targetFrames(), 968u, "the next start keeps the late event, its band and a quarter packet above a period and a packet");
	}

	// The pair of #658: a DAC at 96 kHz with 512-frame periods and a
	// measurement microphone that delivers 10 ms packets 18 ppm slow, on a
	// machine whose playback events came up to 431 frames off their period.
	Simulation reportedPair()
	{
		Simulation s;
		s.rate = 96000;
		s.periodFrames = 512;
		s.statedPacketFrames = 960;
		s.packetFrames = 960;
		s.ppm = -18.0;
		s.seconds = 30.0;
		s.start.arrivalFrames = 960;
		s.start.lateFrames = 431;
		return s;
	}

	TEST_CASE(DriftFollowerTests, testFollowerAlignsOnceAfterAStall)
	{
		// The stream thread is not run for a while, the playback clock loses
		// that time and the recorder's frames of it are in the queue. They
		// are dropped in one take a quarter of a second later, not a frame a
		// period for seconds (12 ms took 1020 periods, 5.5 s, before).
		for (double stall : {0.012, 0.0256, 0.05})
		{
			Simulation s = reportedPair();
			s.stallAtSeconds = 10.0;
			s.stallSeconds = stall;
			const Outcome out = simulate(s);
			const double lostFrames = stall * s.rate;
			harness.expectEqual(out.largeDropsAfterStall, 1ull, at(stall, "one take aligns the level after the stall"));
			harness.expectEqual(out.singleDropsAfterStall, 0ull, at(stall, "no frame is dropped a period at a time"));
			harness.expectEqual(out.singleRepeatsAfterStall, 0ull, at(stall, "no frame is repeated"));
			harness.expectEqual(out.heldAfterStall, 0ull, at(stall, "no silence is held"));
			harness.expectTrue(static_cast<double>(out.droppedAfterStall) > lostFrames - 128.0
				&& static_cast<double>(out.droppedAfterStall) < lostFrames + 128.0,
				at(stall, "what is dropped is what the playback clock lost, dropped", out.droppedAfterStall));
			harness.expectTrue(out.lastAdjustmentAfterStallSeconds <= wasapi::driftRecoverySeconds,
				at(stall, "the alignment comes within the time the level is measured again"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(stall, "the input does not run dry"));
			harness.expectEqual(out.lostAfterStall, 0ull, at(stall, "the queue held what waited"));
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerLeavesALateEventThatLostNothingAlone)
	{
		// An event that comes late within its period's slack moves the level
		// for that event only. Nothing is aligned.
		Simulation s = reportedPair();
		s.stallAtSeconds = 10.0;
		s.stallSeconds = 0.002;
		s.stallLosesNothing = true;
		const Outcome out = simulate(s);
		harness.expectEqual(out.droppedAfterStall, 0ull, "nothing is dropped after an event 2 ms late");
		harness.expectEqual(out.heldAfterStall, 0ull, "nothing is held after an event 2 ms late");
	}

	TEST_CASE(DriftFollowerTests, testFollowerHoldsOnceAfterTheRecorderLostAPacket)
	{
		// The other direction: the recorder loses a packet and the level
		// falls by it. A period that then finds the queue short is silence,
		// which gives the level a period back; the follower holds the rest
		// as silence once, and does not repeat a frame a period for
		// hundreds of periods (391 before).
		Simulation s = reportedPair();
		s.losePacketAtSeconds = 10.0;
		const Outcome out = simulate(s);
		// Until a quarter second has shown the jump, the average asks for a
		// frame a period: two quarter seconds of periods at most.
		harness.expectTrue(out.singleRepeatsAfterStall <= 96, "few frames are repeated a period at a time, repeated " + std::to_string(out.singleRepeatsAfterStall));
		harness.expectEqual(out.droppedAfterStall, 0ull, "nothing is dropped");
		const uint64_t restored = out.heldAfterStall + out.singleRepeatsAfterStall + out.underrunsAfter * s.periodFrames;
		harness.expectTrue(out.heldAfterStall != 0 && restored > 960 - 128 && restored < 960 + 128,
			"silence and repeats make up for the packet that was lost: held " + std::to_string(out.heldAfterStall) + ", repeated "
			+ std::to_string(out.singleRepeatsAfterStall) + ", periods run dry " + std::to_string(out.underrunsAfter));
		harness.expectTrue(out.lastAdjustmentAfterStallSeconds < 1.0, "the alignment is over within a second");
	}

	// The reported pair with the input reserve: 50 ms, and a queue that has
	// room for the target with the reserve on either side of it.
	Simulation reportedPairWithReserve()
	{
		Simulation s = reportedPair();
		s.start.reserveFrames = static_cast<unsigned>(s.rate * wasapi::driftReserveSeconds);
		s.capacityFrames = wasapi::followerQueueFrames(s.rate, s.periodFrames) + 2 * static_cast<size_t>(s.start.reserveFrames);
		return s;
	}

	TEST_CASE(DriftFollowerTests, testFollowerWithAReserveLeavesDriftAlone)
	{
		// Ten minutes of 18 ppm either way move the level by about a
		// thousand frames, well inside the reserve: no frame is dropped,
		// repeated or held, where without the reserve one is corrected about
		// twice a second from the first minute on.
		const unsigned plainTarget = simulate(reportedPair()).target;
		for (double ppm : {-18.0, 18.0})
		{
			Simulation s = reportedPairWithReserve();
			s.ppm = ppm;
			s.seconds = 600.0;
			const Outcome out = simulate(s);
			harness.expectEqual(out.dropsAfter, 0ull, at(ppm, "no frame is dropped"));
			harness.expectEqual(out.repeatsAfter, 0ull, at(ppm, "no frame is repeated"));
			harness.expectEqual(out.heldAfter, 0ull, at(ppm, "no silence is held"));
			harness.expectEqual(out.underrunsAfter, 0ull, at(ppm, "the input does not run dry"));
			harness.expectEqual(out.lostAfter, 0ull, at(ppm, "the queue does not overflow"));
			harness.expectEqual(out.otherSteps, 0ull, at(ppm, "the recording is whole"));
			harness.expectTrue(out.target >= plainTarget + s.start.reserveFrames - 64 && out.target <= plainTarget + s.start.reserveFrames + 64,
				at(ppm, "the target is the reserve above the plain one, target", out.target));

			Simulation plain = reportedPair();
			plain.ppm = ppm;
			plain.seconds = 600.0;
			const Outcome before = simulate(plain);
			harness.expectTrue(before.dropsAfter + before.repeatsAfter > 500, at(ppm, "without the reserve the drift is corrected frame by frame, frames", before.dropsAfter + before.repeatsAfter));
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerWithAReserveAlignsOnceAtItsEnd)
	{
		// 200 ppm crosses 50 ms in 250 s. The level then goes back to the
		// target in one take, and again 250 s later: two takes in ten
		// minutes, each of about the reserve, and no frame in between.
		for (double ppm : {-200.0, 200.0})
		{
			Simulation s = reportedPairWithReserve();
			s.ppm = ppm;
			s.seconds = 600.0;
			const Outcome out = simulate(s);
			const uint64_t moved = out.dropsAfter + out.heldAfter;
			harness.expectEqual(out.repeatsAfter, 0ull, at(ppm, "no frame is repeated"));
			harness.expectEqual(ppm > 0 ? out.heldAfter : out.dropsAfter, 0ull, at(ppm, "nothing is aligned the wrong way"));
			if (ppm > 0)
				harness.expectEqual(out.largeDrops, 2ull, at(ppm, "two takes drop"));
			harness.expectTrue(moved > 2ull * s.start.reserveFrames - 256 && moved < 2ull * s.start.reserveFrames + 256,
				at(ppm, "two alignments of about the reserve, frames", moved));
			harness.expectEqual(out.underrunsAfter, 0ull, at(ppm, "the input does not run dry"));
			harness.expectEqual(out.lostAfter, 0ull, at(ppm, "the queue does not overflow"));
		}
	}

	TEST_CASE(DriftFollowerTests, testFollowerWithAReserveUndoesAJumpToWhereTheLevelWas)
	{
		// A stall and a lost packet are undone as without a reserve, though
		// both leave the level inside it: the distance between what is
		// played and what is recorded must not change in the middle of a
		// stream.
		{
			Simulation s = reportedPairWithReserve();
			s.stallAtSeconds = 10.0;
			s.stallSeconds = 0.0256;
			const Outcome out = simulate(s);
			const double lostFrames = s.stallSeconds * s.rate;
			harness.expectEqual(out.largeDropsAfterStall, 1ull, "one take undoes the stall");
			harness.expectEqual(out.singleDropsAfterStall + out.singleRepeatsAfterStall + out.heldAfterStall, 0ull, "nothing else is adjusted after the stall");
			harness.expectTrue(static_cast<double>(out.droppedAfterStall) > lostFrames - 128.0 && static_cast<double>(out.droppedAfterStall) < lostFrames + 128.0,
				"what is dropped is what the playback clock lost, dropped " + std::to_string(out.droppedAfterStall));
		}
		{
			Simulation s = reportedPairWithReserve();
			s.losePacketAtSeconds = 10.0;
			const Outcome out = simulate(s);
			harness.expectEqual(out.singleRepeatsAfterStall + out.droppedAfterStall, 0ull, "nothing is repeated or dropped after the lost packet");
			harness.expectEqual(out.underrunsAfter, 0ull, "the reserve keeps the input from running dry");
			harness.expectTrue(out.heldAfterStall > 960 - 128 && out.heldAfterStall < 960 + 128,
				"the silence held is the packet that was lost, held " + std::to_string(out.heldAfterStall));
		}
	}

	TEST_CASE(DriftFollowerTests, testUnbufferedSamplesMatchOriginalFollower)
	{
		// FNV-1a over every delivered 32-bit value, including the silent
		// pre-roll, measured with the original #658 queue and follower.
		const uint64_t original[] = {
			15775466576570602557ull, 16693637186020740434ull, 10048442302747685789ull, 13636443582377428573ull,
			11059344353005408381ull, 7348665731527064669ull, 4751771505965740782ull, 859511176944990909ull,
		};
		unsigned index = 0;
		for (double phase : recorderPhases)
		{
			Simulation s;
			s.phase = phase;
			s.ppm = 200.0;
			s.fingerprint = true;
			const Outcome out = simulate(s);
			harness.expectEqual(out.hash, original[index++], at(phase, "every sample matches the original"));
			harness.expectEqual(out.dropsAfter, 559ull, at(phase, "the original drop count"));
			harness.expectEqual(out.repeatsAfter + out.heldAfter + out.underrunsAfter, 0ull, at(phase, "no other adjustment"));
		}
	}

	Simulation loopbackPair(double phase)
	{
		Simulation s;
		s.rate = 96000;
		s.periodFrames = 2048;
		s.packetFrames = s.statedPacketFrames = 960;
		s.deviceClocks = true;
		s.phase = phase;
		s.ppm = -18.8;
		s.eventJitterSeconds = 0.00424;
		s.start.reserveFrames = 4800;
		s.capacityFrames = wasapi::followerQueueFrames(s.rate, s.periodFrames) + 2 * static_cast<size_t>(s.start.reserveFrames);
		return s;
	}

	TEST_CASE(DriftFollowerTests, testLoopbackStartsOnTheSameDelay)
	{
		double peak = 0.0;
		unsigned index = 0;
		for (double phase : recorderPhases)
		{
			Simulation s = loopbackPair(phase);
			s.seconds = 1.25;
			for (unsigned run = 0; run < 20; run++)
			{
				s.initialBurst = run == 18;
				s.seed = 658 + 20 * index + run;
				s.phase = recorderPhases[(index + run) % std::size(recorderPhases)];
				const Outcome out = simulate(s);
				harness.require(out.periodsMeasured != 0, at(s.phase, "input was delivered after landing"));
				harness.expect(out.silentBeforeFirstTake && out.firstTakeCall == out.settleCall, at(s.phase, "no recording precedes landing"));
				harness.expectEqual(out.target, 8288u, at(s.phase, "the same queue target at every start"));
				harness.expect(out.landingError <= 1.0, at(s.phase, "within one frame on the first period"));
				peak = std::max(peak, out.landingError);
				s.start = out.learned;
			}
			index++;
		}
		std::printf("loopback 8 x 20 starts: landing peak %.6f frames\n", peak);
	}

	TEST_CASE(DriftFollowerTests, testClockedLandingWaitsForTimestampsAndAdvancesWithinABridge)
	{
		for (double phase : recorderPhases)
		{
			Simulation s = loopbackPair(phase);
			s.bridge = 4;
			s.periodFrames = 512;
			s.seconds = 1.5;
			s.packetTimes = false;
			const Outcome untimed = simulate(s);
			harness.expect(untimed.firstTakeCall == 0 && untimed.silentBeforeFirstTake, at(phase, "no landing on a flagged timestamp"));
			// A recorder that never gives a packet time does not keep the
			// input silent: after two seconds the queue-only follower runs.
			s.seconds = 6.0;
			const Outcome fallBack = simulate(s);
			harness.expect(fallBack.firstTakeCall != 0 && fallBack.silentBeforeFirstTake,
				at(phase, "without packet times the queue-only follower delivers the input"));
			harness.expect(static_cast<double>(fallBack.firstTakeCall) * s.periodFrames < 4.0 * s.rate,
				at(phase, "the fall-back starts within four seconds"));
			harness.expect(fallBack.discardedOnFirstSlot, at(phase, "the queue restarts at slot zero of the device period"));
			harness.expect(fallBack.firstAge <= fallBack.target + s.packetFrames, at(phase, "no stale audio at fall-back, age", static_cast<uint64_t>(fallBack.firstAge)));
			harness.expect(fallBack.alignmentDrop <= s.packetFrames, at(phase, "no large settling drop after fall-back", fallBack.alignmentDrop));
			std::printf("fallback %.3f: age %.3f, target %u, settling drop %u\n", phase, fallBack.firstAge, fallBack.target, fallBack.alignmentDrop);
			s.seconds = 2.0;
			s.packetTimes = true;
			s.start.haveLearnedPpm = true;
			s.start.learnedPpm = s.ppm;
			const Outcome timed = simulate(s);
			harness.expect(timed.periodsMeasured > 300 && timed.earlyPeak <= 1.0, at(phase, "four periods use the same clock reading without repeating a position"));
		}
	}

	TEST_CASE(DriftFollowerTests, testClockedPacketGapsAndReadTimeStamps)
	{
		double before = 0.0, after = 0.0, stamped = 0.0;
		for (double phase : recorderPhases)
		{
			Simulation s = loopbackPair(phase);
			s.seconds = 3.0;
			s.start.haveLearnedPpm = true;
			s.start.learnedPpm = s.ppm;
			s.losePacketAtSeconds = 0.055;
			const Outcome early = simulate(s);
			harness.expect(early.periodsMeasured != 0 && early.landingError <= 1.0 && early.firstTakenValue >= 5 * 960,
				at(phase, "the filter history and the first delivered period are after the gap"));
			before = std::max(before, early.landingError);
			s.losePacketAtSeconds = 1.25;
			const Outcome late = simulate(s);
			harness.expect(late.periodsRecovered != 0 && late.recoveredPeak <= 1.0 && late.heldAfterStall >= 959 && late.heldAfterStall <= 961,
				at(phase, "a missing packet after landing is restored by the jump recovery"));
			after = std::max(after, late.recoveredPeak);
			s.losePacketAtSeconds = 0.0;
			s.stampedAtRead = true;
			s.packetsPerBurst = 3;
			const Outcome read = simulate(s);
			harness.expect(read.periodsMeasured != 0 && read.earlyPeak <= 1.0, at(phase, "a common read stamp is the end of the burst"));
			stamped = std::max(stamped, read.earlyPeak);
		}
		std::printf("clocked gaps: before %.6f, after %.6f; read burst %.6f frames\n", before, after, stamped);
	}

	TEST_CASE(DriftFollowerTests, testStaleRecorderUsesQueueBounds)
	{
		for (int change : {-48, 48})
		{
			wasapi::DriftFollower follower;
			wasapi::DriftFollower::Start start;
			start.reserveFrames = 2400;
			follower.reset(48000, 480, 480, 480, start);
			size_t pending = 0;
			uint64_t recorded = 0;
			unsigned maxDistance = 0;
			for (unsigned i = 0; i < 400; i++)
			{
				const uint64_t nanos = 1000000000ull + i * 10000000ull;
				const unsigned count = static_cast<unsigned>(480 + (i > 250 ? change : 0));
				const uint64_t stamp = i < 140 ? nanos - 10000000ull : 0;
				follower.recorderClock(recorded, stamp, count);
				follower.packet(count, stamp, nanos, count);
				pending += count;
				recorded += count;
				follower.playbackClock(i * 480, nanos, i * 480);
				const auto take = follower.beforeTake(pending, nanos);
				if (i > 250)
				{
					const int distance = static_cast<int>(pending) - static_cast<int>(follower.targetFrames());
					maxDistance = std::max(maxDistance, static_cast<unsigned>(std::abs(distance)));
				}
				const size_t consumed = take.drop + take.step.consumed(480 - take.hold);
				if (pending >= consumed)
					pending -= consumed;
			}
			std::printf("stale %d: max queue deviation %u, alignments %llu\n", change, maxDistance, static_cast<unsigned long long>(follower.realignments()));
			harness.expect(follower.followedByClocks() && follower.staleAlignments() != 0 && follower.staleAlignments() == follower.realignments()
				&& maxDistance <= 2400 + 48,
				"a stale clock cannot drain or overfill the queue");
		}
	}

	TEST_CASE(DriftFollowerTests, testLoopbackDelayAcrossSweeps)
	{
		double firstEarly = 0.0, firstLate = 0.0, learnedPeak = 0.0, recoveredPeak = 0.0;
		for (double phase : recorderPhases)
		{
			Simulation s = loopbackPair(phase);
			s.seconds = 60.25; // at least 60 s after pre-roll
			const Outcome first = simulate(s);
			harness.require(first.periodsMeasured * s.periodFrames >= 60ull * s.rate, at(phase, "a complete first sweep"));
			harness.expect(first.latePeak <= 3.0, at(phase, "within three frames after 10 s without a seed"));
			firstEarly = std::max(firstEarly, first.earlyPeak);
			firstLate = std::max(firstLate, first.latePeak);
			harness.require(first.learned.haveLearnedPpm, at(phase, "the first sweep learned a ratio"));
			s.start = first.learned;
			s.seed++;
			const Outcome next = simulate(s);
			harness.require(next.periodsMeasured * s.periodFrames >= 60ull * s.rate, at(phase, "a complete seeded sweep"));
			harness.expectEqual(next.dropsAfter + next.heldAfter + next.repeatsAfter + next.underrunsAfter + next.lostAfter, 0ull,
				at(phase, "no jumps, held silence or queue losses after landing"));
			const double peak = std::max(next.earlyPeak, next.latePeak);
			harness.expect(peak <= 1.0, at(phase, "within one frame for the entire seeded sweep"));
			learnedPeak = std::max(learnedPeak, peak);

			s.packetsPerBurst = 3;
			s.stallAtSeconds = 20.0;
			s.stallSeconds = 0.05;
			const Outcome stalled = simulate(s);
			harness.require(stalled.periodsRecovered != 0, at(phase, "input continued past the stall"));
			harness.expectEqual(stalled.largeDropsAfterStall, 1ull, at(phase, "one alignment after the stall"));
			harness.expectEqual(stalled.underrunsAfter + stalled.lostAfter, 0ull, at(phase, "bursts and a stall fit the reserve"));
			harness.expect(stalled.recoveredPeak <= 1.0, at(phase, "within one frame a second after the stall"));
			recoveredPeak = std::max(recoveredPeak, stalled.recoveredPeak);
		}
		std::printf("loopback peak frames: fresh before 10 s %.6f, after %.6f; seeded %.6f; bursts after stall %.6f\n",
			firstEarly, firstLate, learnedPeak, recoveredPeak);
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
