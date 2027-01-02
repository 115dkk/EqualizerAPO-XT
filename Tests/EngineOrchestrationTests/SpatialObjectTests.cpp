/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from the BIO renderer plug-in for Native Spatial Pipe, Copyright (C) 2026 Bio.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numbers>
#include <numeric>
#include <random>
#include <span>
#include <stdexcept>
#include <vector>

#include "filters/SpatialObjectsCommand.h"
#include "spatial/ObjectMetadata.h"
#include "audio/AudioObjectBeds.h"
#include "spatial/ObjectMixer.h"
#include "SpatialCaptureFixture.h"

#include "../TestHarness.h"

namespace
{
	using namespace eapo::spatial;
	constexpr unsigned blockFrames = 480;
	constexpr uint32_t positionValid = static_cast<uint32_t>(ObjectFlag::PositionValid);
	constexpr uint32_t roomPosition = static_cast<uint32_t>(ObjectFlag::RoomPosition);
	constexpr uint32_t ends = static_cast<uint32_t>(ObjectFlag::Ends);
	constexpr uint32_t fresh = static_cast<uint32_t>(ObjectFlag::Fresh);

	SpeakerLayout bio22()
	{
		return SpeakerLayout({
			{L"FL", -30}, {L"FC", 0}, {L"FR", 30}, {L"SL", -90}, {L"SR", 90}, {L"BL", -150}, {L"BR", 150},
			{L"HFL", -30, 35}, {L"HFR", 30, 35}, {L"HFC", 0, 35}, {L"HSL", -110, 35}, {L"HSR", 110, 35},
			{L"TFL", -45, 35}, {L"TFR", 45, 35}, {L"TML", -90, 35}, {L"TMR", 90, 35},
			{L"TBL", -135, 35}, {L"TBR", 135, 35}, {L"TC", 0, 90}, {L"FWL", -60}, {L"FWR", 60}, {L"LFE"}
		});
	}

	SpeakerLayout bed714()
	{
		return SpeakerLayout({
			{L"FL", -30}, {L"FR", 30}, {L"FC", 0}, {L"LFE"}, {L"SL", -90}, {L"SR", 90}, {L"BL", -150},
			{L"BR", 150}, {L"TFL", -45, 45}, {L"TFR", 45, 45}, {L"TBL", -135, 45}, {L"TBR", 135, 45}
		});
	}

	std::array<double, 3> direction(double azimuth, double elevation)
	{
		const double az = azimuth * std::numbers::pi / 180.0;
		const double el = elevation * std::numbers::pi / 180.0;
		return {std::sin(az) * std::cos(el), std::cos(az) * std::cos(el), std::sin(el)};
	}

	std::array<double, 3> randomDirection(std::mt19937& random)
	{
		const double azimuth = std::uniform_real_distribution<double>(-180, 180)(random);
		const double elevation = std::uniform_real_distribution<double>(-30, 90)(random);
		return direction(azimuth, elevation);
	}

	bool rejectsLayout(const std::vector<Speaker>& speakers)
	{
		try
		{
			const SpeakerLayout layout(speakers);
		}
		catch (const std::invalid_argument&)
		{
			return true;
		}
		return false;
	}

	void checkPanning(test::Harness& harness, const SpeakerLayout& layout)
	{
		const VbapTable table(layout);
		harness.require(table.triangleCount() > 0, "VBAP triangulates the layout");
		std::vector<double> gains(layout.size(), -1.0);
		for (size_t i = 0; i < layout.size(); ++i)
		{
			if (i == layout.lfe())
				continue;
			table.pan(direction(layout[i].azimuthDeg, layout[i].elevationDeg), gains);
			for (size_t c = 0; c < layout.size(); ++c)
				harness.expectNear(gains[c], c == i ? 1.0 : 0.0, 1e-9, "VBAP at a speaker hits only that speaker");
		}

		// The largest coplanar hull faces on these layouts are quadrilaterals.
		constexpr unsigned largestFan = 4;
		std::mt19937 random(651);
		for (int i = 0; i < 20'000; ++i)
		{
			table.pan(randomDirection(random), gains);
			double power = 0.0;
			unsigned active = 0;
			for (double gain : gains)
			{
				harness.require(std::isfinite(gain) && gain >= 0.0, "VBAP gains are finite and nonnegative");
				power += gain * gain;
				if (gain != 0.0)
					++active;
			}
			harness.require(gains[layout.lfe()] == 0.0, "VBAP never targets LFE");
			harness.require(test::nearlyEqual(power, 1.0, 1e-9), "VBAP preserves power");
			harness.require(active <= 3 + largestFan, "VBAP uses no more than a triangle and its fan");
		}
	}

	ObjectMixerOptions mixerOptions(double strength)
	{
		ObjectMixerOptions options;
		options.lowFrequencyStrength = strength;
		options.maxStreams = 2;
		options.maxFrames = blockFrames;
		return options;
	}

	ObjectRecord movingObject(double azimuth, double elevation = 0.0)
	{
		const auto d = direction(azimuth, elevation);
		return {1, blockFrames, 1, positionValid, static_cast<float>(d[0]), static_cast<float>(d[2]),
			static_cast<float>(-d[1]), 1.0f};
	}

	struct Packet
	{
		explicit Packet(uint32_t count = 1)
			: objects(count), properties(count * objectRecordBytes), pcm(size_t(count) * blockFrames, 1.0f)
		{
		}

		void set(size_t index, const ObjectRecord& record)
		{
			const size_t offset = index * objectRecordBytes;
			std::memcpy(&properties[offset], &record.identity, 4);
			std::memcpy(&properties[offset + 4], &record.frames, 4);
			std::memcpy(&properties[offset + 8], &record.type, 4);
			std::memcpy(&properties[offset + 12], &record.flags, 4);
			std::memcpy(&properties[offset + 16], &record.x, 4);
			std::memcpy(&properties[offset + 20], &record.y, 4);
			std::memcpy(&properties[offset + 24], &record.z, 4);
			std::memcpy(&properties[offset + 28], &record.gain, 4);
		}

		void add(ObjectMixer& mixer, unsigned stream = 0) const
		{
			test::activeHarness().require(mixer.addStream(stream, objects, properties.data(), pcm.data()),
				"mixer accepts a valid packet");
		}

		uint32_t objects;
		std::vector<uint8_t> properties;
		std::vector<float> pcm;
	};

	struct Output
	{
		explicit Output(const SpeakerLayout& layout)
			: samples(layout.size() * blockFrames, -9.0), planes(layout.size())
		{
			for (size_t c = 0; c < layout.size(); ++c)
				planes[c] = samples.data() + c * blockFrames;
		}

		void render(ObjectMixer& mixer, const Packet& packet)
		{
			mixer.beginBlock(blockFrames);
			packet.add(mixer);
			mixer.endBlock(planes.data());
		}

		std::vector<double> samples;
		std::vector<double*> planes;
	};

	double movingSteps(test::Harness& harness, bool ramp)
	{
		const SpeakerLayout layout = bio22();
		const VbapTable table(layout);
		auto options = mixerOptions(0.0);
		options.ramp = ramp;
		ObjectMixer mixer(layout, options);
		Output output(layout);
		Packet packet;
		std::vector<double> gains(layout.size());
		std::vector<double> previous(layout.size());
		double largest = 0.0;
		for (int block = 0; block < 200; ++block)
		{
			const ObjectRecord record = movingObject(3.0 * block);
			packet.set(0, record);
			output.render(mixer, packet);
			// Use the coordinates actually sent, after float32 quantization.
			table.pan({record.x, -record.z, record.y}, gains);
			for (size_t c = 0; c < layout.size(); ++c)
			{
				for (unsigned i = 0; i < blockFrames; ++i)
				{
					const double sample = output.planes[c][i];
					if (block || i)
						largest = (std::max)(largest, std::abs(sample - previous[c]));
					previous[c] = sample;
				}
				harness.expectNear(previous[c], gains[c], 1e-9, "moving object reaches the VBAP target at block end");
			}
		}
		return largest;
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialMetadataTranslation)
{
	using namespace spatial_test::metadata;
	constexpr std::array<uint8_t, 20> firstRecord{
		0xE4, 0x5B, 0x87, 0x56, 0xE0, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
		0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00
	};
	constexpr std::array<uint8_t, 204> twoItems{
		0xCC, 0x00, 0x02, 0x5A, 0x02, 0x00, 0x08, 0x00, 0xC0, 0x03, 0x00, 0x00,
		0x00, 0x00, 0x5F, 0x00, 0x00, 0x00, 0x5B, 0x00, 0x0D, 0x0A, 0x00, 0x06,
		0x01, 0x00, 0x10, 0x0B, 0xFF, 0x7F, 0x09, 0xD7, 0x1A, 0x5B, 0x6B, 0xBC,
		0x3B, 0x0C, 0x00, 0x0D, 0x01, 0x14, 0x00, 0x13, 0x00, 0x12, 0x00, 0x06,
		0x00, 0x00, 0x07, 0x03, 0x08, 0x00, 0x15, 0x10, 0x10, 0x10, 0x00, 0x00,
		0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00,
		0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00,
		0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00,
		0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00,
		0x01, 0x5F, 0x00, 0x00, 0x00, 0x5B, 0x00, 0x0D, 0x0A, 0x00, 0x06, 0x01,
		0x00, 0x10, 0x0B, 0xFF, 0x7F, 0x09, 0x19, 0x23, 0x8C, 0x71, 0xBC, 0x3B,
		0x0C, 0x00, 0x0D, 0x01, 0x14, 0x00, 0x13, 0x00, 0x12, 0x00, 0x06, 0x00,
		0x00, 0x07, 0x03, 0x08, 0x00, 0x15, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01,
		0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01,
		0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01,
		0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01,
		0x10, 0x10, 0x10, 0x00, 0x00, 0x01, 0x10, 0x10, 0x10, 0x00, 0x00, 0x01
	};
	ObjectRecord result;
	harness.require(translateMetadataObject(lfeRecord.data(), lfeBlob, result), "decode static LFE");
	harness.expect(result.identity == 0xEF705BE4 && result.frames == 480 && result.type == 0x10 && result.flags == fresh
		&& result.gain == 1 && !result.x && !result.y && !result.z, "LFE is unpositioned at unity gain");
	harness.require(translateMetadataObject(dynamicRecord.data(), dynamicBlob, result), "decode dynamic object");
	harness.expect(result.identity == 0x56875BE4 && result.frames == 480 && result.type == 1 && result.gain == 1
		&& result.flags == (positionValid | roomPosition), "dynamic object uses room coordinates without Fresh");
	harness.expect(result.x == 0x0A53 / 32767.0f && result.y == 0x3DEF / 32767.0f && result.z == 0x4444 / 32767.0f,
		"room coordinates are normalized independently");
	harness.require(translateMetadataObject(firstRecord.data(), twoItems, result), "decode first-block object with two items");
	harness.expect(result.flags == (fresh | positionValid | roomPosition) && result.x == 8985 / 32767.0f
		&& result.y == 29068 / 32767.0f && result.z == 15292 / 32767.0f, "the last item supplies the current position");
	auto changed = twoItems;
	changed[14 + 95 + 6] = 3; // Only the first three fields, followed by padding.
	harness.require(translateMetadataObject(dynamicRecord.data(), changed, result) && !result.flags
		&& !result.x && !result.y && !result.z, "an absent final position does not inherit an earlier item");
	changed[30] = 0xFF;
	harness.expectFalse(translateMetadataObject(dynamicRecord.data(), changed, result), "even a superseded item must parse");
	harness.require(translateMetadataObject(lfeRecord.data(), dynamicBlob, result) && result.flags == fresh
		&& !result.x && !result.y && !result.z, "static objects ignore valid position tags");
}

TEST_CASE(EngineOrchestrationTests, testSpatialMetadataRejections)
{
	using namespace spatial_test::metadata;
	ObjectRecord result;
	for (size_t length = 0; length < dynamicBlob.size(); ++length)
		harness.expectFalse(translateMetadataObject(dynamicRecord.data(), std::span(dynamicBlob).first(length), result),
			"truncated metadata never decodes");
	auto reject = [&](size_t at, uint8_t value, const char* reason)
	{
		auto bytes = dynamicBlob;
		bytes[at] = value;
		harness.expectFalse(translateMetadataObject(dynamicRecord.data(), bytes, result), reason);
	};
	reject(0, 110, "total exceeds the span");
	reject(2, 3, "wrong magic");
	reject(4, 0, "no items");
	reject(4, 2, "missing second item");
	reject(14, 96, "item overruns total");
	reject(17, 1, "item length uses all four bytes");
	reject(18, 90, "payload and item sizes disagree");
	reject(20, 14, "field count exceeds the item");
	reject(21, 0xFF, "unknown tag");
	reject(28, 0xFE, "unknown gain encoding");
	for (size_t at : {31u, 33u, 35u})
	{
		auto bytes = dynamicBlob;
		bytes[at] = 0;
		bytes[at + 1] = 0x80;
		harness.expectFalse(translateMetadataObject(dynamicRecord.data(), bytes, result), "position exceeds 0x7FFF");
	}
	auto bytes = dynamicBlob;
	--bytes[14];
	--bytes[18];
	harness.expectFalse(translateMetadataObject(dynamicRecord.data(), bytes, result), "field crosses the item boundary");
	--bytes[20];
	harness.expectFalse(translateMetadataObject(dynamicRecord.data(), bytes, result), "unclaimed byte after the last item");
}

TEST_CASE(EngineOrchestrationTests, testSpatialLayout)
{
	harness.expect(rejectsLayout({{L"A"}, {L"B"}, {L"C"}}), "three speakers are too few");
	std::vector<Speaker> many;
	for (int i = 0; i < 33; ++i)
		many.push_back({std::to_wstring(i)});
	harness.expect(rejectsLayout(many), "33 speakers exceed the layout limit");
	harness.expect(rejectsLayout({{L"FL"}, {L"FR"}, {L"FC"}, {L"fl"}}), "speaker names ignore ASCII case");
	harness.expect(rejectsLayout({{L"FL"}, {L"FR"}, {L"FC"}, {L""}}), "empty speaker name is invalid");
	const double missing = std::numeric_limits<double>::quiet_NaN();
	harness.expect(rejectsLayout({{L"FL", missing}, {L"FR"}, {L"FC"}, {L"SL"}}), "NaN angle is invalid");
	const auto layout = bio22();
	harness.expectEqual(layout.find(L"tBr"), size_t(17), "lookup ignores case");
	harness.expectEqual(layout.find(L"TB"), SpeakerLayout::npos, "a prefix does not match");
	harness.expectEqual(layout.lfe(), size_t(21), "LFE has its own index");
}

TEST_CASE(EngineOrchestrationTests, testSpatialVbap)
{
	checkPanning(harness, bio22());
	checkPanning(harness, bed714());
}

TEST_CASE(EngineOrchestrationTests, testSpatialMirror)
{
	const auto layout = bio22();
	const VbapTable table(layout);
	constexpr std::array<size_t, 22> mirror{2, 1, 0, 4, 3, 6, 5, 8, 7, 9, 11, 10, 13, 12, 15, 14, 17, 16, 18, 20, 19, 21};
	std::array<double, 22> original{}, reflected{};
	std::mt19937 random(2026);
	for (int i = 0; i < 2'000; ++i)
	{
		const auto d = randomDirection(random);
		table.pan(d, original);
		table.pan({-d[0], d[1], d[2]}, reflected);
		for (size_t c = 0; c < mirror.size(); ++c)
			harness.require(test::nearlyEqual(original[c], reflected[mirror[c]], 1e-9), "bio22 mirrors left and right");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialHorizontalPair)
{
	const auto layout = bed714();
	const VbapTable table(layout);
	std::vector<double> gains(layout.size());
	table.pan(direction(15, 0), gains);
	const double angle = std::numbers::pi / 12;
	const double right = std::sin(angle) / std::sin(2 * angle);
	const double centre = std::cos(angle) - right * std::cos(2 * angle);
	const double norm = std::hypot(centre, right);
	for (size_t c = 0; c < layout.size(); ++c)
	{
		const double expected = c == layout.find(L"FC") ? centre : c == layout.find(L"FR") ? right : 0.0;
		harness.expectNear(gains[c], expected / norm, 1e-9, "azimuth 15 agrees with two-dimensional VBAP");
	}
	table.pan({0, 0, 0}, gains);
	harness.expectNear(gains[layout.find(L"FC")], 1.0, 1e-9, "zero length means front");
	table.pan({0, 0, 1}, gains);
	for (size_t c = 0; c < layout.size(); ++c)
		harness.expectNear(gains[c], c >= 8 ? 0.5 : 0.0, 1e-9, "the top fan shares its centre equally");
}

TEST_CASE(EngineOrchestrationTests, testSpatialNormalizerBypass)
{
	LowFrequencyNormalizer stage(1, 0.0, 48'000, blockFrames);
	harness.expectFalse(stage.enabled(), "zero strength disables correction");
	harness.expectEqual(stage.latencyFrames(), 0u, "bypass has no latency");
	std::array<double, 5> signal{1.0, -0.25, 0.0, 2.0, -3.5};
	const auto before = signal;
	stage.process(0, signal.data(), before.data(), before.data(), 5);
	harness.expect(signal == before, "bypass ignores both correction inputs");
}

TEST_CASE(EngineOrchestrationTests, testSpatialNormalizerIdentity)
{
	LowFrequencyNormalizer stage(1, 0.5, 48'000, 4096);
	harness.expect(stage.enabled(), "positive strength enables correction");
	harness.expectEqual(stage.latencyFrames(), 0u, "enabled correction has no fixed latency");
	std::vector<double> signal(4097, -1.0);
	const auto before = signal;
	stage.process(0, signal.data(), before.data(), before.data(), 4097);
	harness.expect(signal == before, "oversized block is untouched");
	for (unsigned frames : {1u, 479u, 480u, 7u, 4096u})
	{
		std::iota(signal.begin(), signal.end(), 0.0);
		signal[0] = -0.0;
		const auto input = signal;
		stage.process(0, signal.data(), nullptr, nullptr, frames);
		harness.expect(std::memcmp(signal.data(), input.data(), frames * sizeof(double)) == 0,
			"without correction the main signal is bit-exact and undelayed");
	}
}

static double targetMagnitude(std::span<const double> gains, double frequency, double strength)
{
	const double taper = (std::max)(0.0, 1.0 - 8.5e-5 * frequency);
	const double p = 2.0 - 0.5 * std::sqrt(strength) * (1.0 + taper * std::cos(4.7 * std::tanh(4.5e-4 * frequency)));
	double power = 0.0;
	for (double gain : gains)
		power += std::pow(gain, p);
	// The gains have unit energy, so phi is the reciprocal of their p-norm.
	return std::pow(power, -1.0 / p);
}

TEST_CASE(EngineOrchestrationTests, testSpatialNormalizerMagnitude)
{
	constexpr double rate = 48'000.0;
	std::vector<double> pans[] = {{1, 1}, {3, 1}, {1, 1, 1}, {4, 2, 1}, {1, 1, 1, 1}};
	for (auto& gains : pans)
	{
		const double norm = std::sqrt(std::inner_product(gains.begin(), gains.end(), gains.begin(), 0.0));
		for (double& gain : gains)
			gain /= norm;
	}
	for (double strength : {0.5, 1.0})
	{
		LowFrequencyNormalizer stage(1, strength, rate, blockFrames);
		double worst = 0.0;
		for (const auto& gains : pans)
		{
			const auto fit = stage.fit(gains);
			std::array<double, blockFrames> signal{1.0}, m1{fit.a1}, m2{fit.a2};
			stage.reset();
			stage.process(0, signal.data(), m1.data(), m2.data(), blockFrames);
			for (unsigned k = 0; k < 64; ++k)
			{
				const double frequency = 20.0 * std::pow(1000.0, k / 63.0);
				const double omega = 2.0 * std::numbers::pi * frequency / rate;
				std::complex<double> response{};
				for (unsigned i = 0; i < blockFrames; ++i)
					response += signal[i] * std::polar(1.0, -omega * i);
				const double target = targetMagnitude(gains, frequency, strength);
				const double error = std::abs(20.0 * std::log10(std::abs(response) / target));
				harness.require(std::isfinite(error), "finite magnitude error");
				worst = (std::max)(worst, error);
			}
		}
		std::printf("Spatial normalizer strength %.1f: worst magnitude error %.9f dB\n", strength, worst);
		harness.expect(worst <= (strength == 0.5 ? 0.2 : 0.6), "magnitude tracks the frequency-dependent p-norm");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialNormalizerCausality)
{
	LowFrequencyNormalizer stage(1, 0.5, 48'000, blockFrames);
	std::array<double, blockFrames> signal{};
	const std::array<double, blockFrames> impulse{1.0};
	stage.process(0, signal.data(), impulse.data(), nullptr, blockFrames);
	harness.expect(signal[0] != 0.0 && signal[128] != 0.0, "correction spans frames 0 through 128");
	harness.expect(std::all_of(signal.begin() + 129, signal.end(), [](double v) { return v == 0.0; }),
		"correction ends after frame 128");
}

TEST_CASE(EngineOrchestrationTests, testSpatialNormalizerBlockSizes)
{
	constexpr unsigned count = 8193;
	std::mt19937 random(651);
	std::uniform_real_distribution<double> sample(-1.0, 1.0);
	std::vector<double> input(count), m1(count), m2(count);
	for (unsigned i = 0; i < count; ++i)
	{
		input[i] = sample(random);
		m1[i] = sample(random);
		m2[i] = sample(random);
	}
	LowFrequencyNormalizer stage(1, 0.5, 48'000, 4096);
	auto render = [&](unsigned frames) {
		stage.reset();
		auto output = input;
		for (unsigned i = 0; i < count; i += frames)
			stage.process(0, &output[i], &m1[i], &m2[i], (std::min)(frames, count - i));
		return output;
	};
	const auto reference = render(1);
	for (unsigned frames : {7u, 480u, 4096u})
	{
		const auto output = render(frames);
		harness.expect(std::memcmp(output.data(), reference.data(), count * sizeof(double)) == 0,
			"block size does not change any output bit");
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialNormalizerFit)
{
	constexpr double strength = 0.5;
	LowFrequencyNormalizer stage(1, strength, 48'000, blockFrames);
	const auto single = stage.fit(std::array{0.0, 1.0, 0.0});
	harness.expectEqual(single.a1, 0.0, "a single speaker needs no first correction");
	harness.expectEqual(single.a2, 0.0, "a single speaker needs no second correction");
	const double g = 1.0 / std::sqrt(2.0);
	const auto fit = stage.fit(std::array{g, g, 0.0});
	std::vector<double> signal(blockFrames);
	const std::vector<double> m1(blockFrames, fit.a1), m2(blockFrames, fit.a2);
	for (int block = 0; block < 8; ++block)
	{
		std::fill(signal.begin(), signal.end(), 1.0);
		stage.process(0, signal.data(), m1.data(), m2.data(), blockFrames);
	}
	// p0(0) = 1, so p(0) = 2 - sqrt(strength).
	const double p = 2.0 - std::sqrt(strength);
	const double expected = std::sqrt(2.0 * g * g) / std::pow(2.0 * std::pow(g, p), 1.0 / p);
	for (double sample : signal)
		harness.expectNear(sample, expected, 1e-6, "settled DC response equals the ratio of gain norms");
	stage.reset();
	std::fill(signal.begin(), signal.end(), 0.0);
	stage.process(0, signal.data(), nullptr, nullptr, blockFrames);
	harness.expect(std::all_of(signal.begin(), signal.end(), [](double v) { return v == 0.0; }), "reset clears both FIR tails");
}

static void checkStaticBed(test::Harness& harness, const SpeakerLayout& layout)
{
	Packet packet(12);
	for (uint32_t i = 0; i < packet.objects; ++i)
	{
		packet.set(i, {i, blockFrames, 1u << (i + 1)});
		std::fill_n(packet.pcm.begin() + size_t(i) * blockFrames, blockFrames, static_cast<float>(i + 1));
	}
	for (double strength : {0.0, 0.5})
	{
		ObjectMixer mixer(layout, mixerOptions(strength));
		harness.expectEqual(mixer.channelCount(), layout.size(), "one output per layout speaker");
		harness.expectEqual(mixer.latencyFrames(), 0u, "mixer adds no fixed latency");
		Output output(layout);
		for (unsigned block = 0; block < 2; ++block)
		{
			output.render(mixer, packet);
			for (size_t c = 0; c < layout.size(); ++c)
			{
				const double expected = static_cast<double>(c + 1);
				for (unsigned i = 0; i < blockFrames; ++i)
					harness.require(output.planes[c][i] == expected, "static bed is sample-exact, including LFE");
			}
		}
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialStaticBed)
{
	checkStaticBed(harness, bed714());
}

TEST_CASE(EngineOrchestrationTests, testSpatialEngineStaticBed)
{
	checkStaticBed(harness, SpeakerLayout({
		{L"L", -30}, {L"R", 30}, {L"C", 0}, {L"LFE"}, {L"SL", -90}, {L"SR", 90}, {L"RL", -150},
		{L"RR", 150}, {L"TFL", -45, 45}, {L"TFR", 45, 45}, {L"TRL", -135, 45}, {L"TRR", 135, 45}
	}));
}

// audit #669 TD-145: the Editor's field asks this which speakers a bed lights.
// Its own table stopped at bit 12, so the beds testSpatialStaticRoutes plays
// through bits 13 and 17 lit nothing.
TEST_CASE(EngineOrchestrationTests, testSpatialBedTableNamesEverySpeakerTheMixerRoutes)
{
	using audio::objectbeds::feeds;
	harness.expect(feeds(1u << 1, L"FL") && feeds(1u << 1, L"l"), "front left answers to both spellings");
	harness.expect(!feeds(1u << 1, L"FR"), "front left does not light front right");
	harness.expect(feeds(1u << 12, L"TBR") && feeds(1u << 12, L"TRR"), "top back right answers to both spellings");
	harness.expect(feeds(1u << 13, L"FL") && feeds(1u << 14, L"R"), "bottom front folds onto the front pair");
	harness.expect(feeds(1u << 15, L"RL") && feeds(1u << 16, L"BR"), "bottom back folds onto the rear pair");
	harness.expect(feeds(1u << 17, L"BL") && feeds(1u << 17, L"RR"), "back centre lights both rears");
	harness.expect(!feeds(1u << 17, L"SL"), "back centre does not light a side");
	harness.expect(!feeds(1u, L"FL") && !feeds(1u << 4, L""), "a dynamic object and an unnamed speaker light nothing");
	harness.expect(feeds((1u << 3) | (1u << 4), L"LFE"), "a type with several bits lights each of them");
}

TEST_CASE(EngineOrchestrationTests, testSpatialStaticRoutes)
{
	const auto layout = bed714();
	ObjectMixer mixer(layout, mixerOptions(0));
	Output output(layout);
	Packet packet(2);
	packet.set(0, {1, blockFrames, 1u << 13});
	packet.set(1, {2, blockFrames, 1u << 17});
	output.render(mixer, packet);
	for (size_t c = 0; c < layout.size(); ++c)
	{
		const bool back = c == layout.find(L"BL") || c == layout.find(L"BR");
		const double expected = back ? 1.0 / std::sqrt(2.0) : c == layout.find(L"FL") ? 1.0 : 0.0;
		for (unsigned i = 0; i < blockFrames; ++i)
			harness.require(test::nearlyEqual(output.planes[c][i], expected, 1e-12), "bottom and back-centre routing");
	}
	const SpeakerLayout floor({{L"FL", -30}, {L"FR", 30}, {L"FC"}, {L"BL", -150}, {L"BR", 150}});
	ObjectMixer floorMixer(floor, mixerOptions(0));
	Output floorOutput(floor);
	Packet top;
	top.set(0, {1, blockFrames, 1u << 9});
	floorOutput.render(floorMixer, top);
	harness.expectEqual(floorMixer.counters().unroutedStatic, uint64_t(1), "missing static speaker counts once");
	harness.expect(std::all_of(floorOutput.samples.begin(), floorOutput.samples.end(), [](double v) { return v == 0.0; }),
		"unroutable static object produces silence");
	std::fill(top.pcm.begin(), top.pcm.end(), 0.0f);
	floorOutput.render(floorMixer, top);
	harness.expectEqual(floorMixer.counters().unroutedStatic, uint64_t(1), "silent static objects do not count");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRoomPanning)
{
	for (bool five : {false, true})
	{
		std::vector<Speaker> speakers;
		harness.require(SpatialObjectsCommand::namedLayout(five ? L"5.1" : L"7.1.4", speakers), "get named layout");
		const SpeakerLayout layout(speakers);
		ObjectMixer mixer(layout, mixerOptions(0));
		Output output(layout);
		Packet packet;
		std::fill(packet.pcm.begin(), packet.pcm.end(), 0.0f);
		packet.pcm[7] = 1.0f;
		auto check = [&](float x, float y, float z, const wchar_t* name, bool room = true)
		{
			const auto target = layout.find(name);
			harness.require(target != SpeakerLayout::npos, "layout contains target speaker");
			packet.set(0, {1, blockFrames, 1, fresh | positionValid | (room ? roomPosition : 0u), x, y, z});
			output.render(mixer, packet);
			for (size_t c = 0; c < layout.size(); ++c)
				for (unsigned i = 0; i < blockFrames; ++i)
					harness.require(test::nearlyEqual(output.planes[c][i], c == target && i == 7 ? 1.0 : 0.0, 1e-6),
						"only the intended speaker receives the undelayed impulse");
		};
		check(0, 0, 0, L"L");
		check(0, 1, 0, five ? L"SL" : L"RL");
		check(1, 1, 0, five ? L"SR" : L"RR");
		if (five)
			continue;
		check(1, 0, 0, L"R");
		check(0.5f, 0, 0, L"C");
		check(0, 0.5f, 0, L"SL");
		check(1, 0.5f, 0, L"SR");
		check(0, 0, 1, L"TFL");
		check(1, 0, 1, L"TFR");
		check(0, 1, 1, L"TRL");
		check(1, 1, 1, L"TRR");
		check(1, 0, 0, L"SR", false);
	}
}

TEST_CASE(EngineOrchestrationTests, testSpatialRoomDirection)
{
	const auto centre = ObjectMixer::roomDirection(0.5, 0.5, 0, 30, 150);
	harness.expect(centre == std::array{0.0, 0.0, 0.0}, "floor centre has no direction; VBAP supplies the front fallback");
	for (double x : {0.0, 0.25, 0.5, 0.75, 1.0})
		for (double y : {0.0, 0.25, 0.5, 0.75, 1.0})
			for (double z : {0.0, 0.5, 1.0})
			{
				const auto d = ObjectMixer::roomDirection(x, y, z, 30, 110);
				harness.expectNear(std::inner_product(d.begin(), d.end(), d.begin(), 0.0),
					x == 0.5 && y == 0.5 && z == 0 ? 0.0 : 1.0, 1e-12,
					"room directions have unit length");
			}
	const auto halfway = ObjectMixer::roomDirection(1, 0, 0.5, 30, 150);
	harness.expectNear(std::atan2(halfway[0], halfway[1]) * 180 / std::numbers::pi, 37.5, 1e-9,
		"the corner warp fades with height");
	harness.expect(ObjectMixer::roomDirection(-1, 2, 3, 30, 150) == ObjectMixer::roomDirection(0, 1, 1, 30, 150),
		"room coordinates clamp to the room");
}

TEST_CASE(EngineOrchestrationTests, testSpatialMotion)
{
	harness.expect(movingSteps(harness, true) < 0.02, "ramp keeps all sample steps below 0.02");
	harness.expect(movingSteps(harness, false) > 0.02, "negative control: disabling ramp produces a step above 0.02");
}

TEST_CASE(EngineOrchestrationTests, testSpatialStreams)
{
	const auto layout = bio22();
	const auto options = mixerOptions(0.5);
	ObjectMixer both(layout, options), first(layout, options), second(layout, options);
	Output sum(layout), a(layout), b(layout);
	Packet left, right;
	for (int block = 0; block < 32; ++block)
	{
		left.set(0, movingObject(-65.0 + 4.0 * block, 15.0));
		right.set(0, movingObject(61.0 - 3.0 * block, 28.0));
		both.beginBlock(blockFrames);
		left.add(both, 0);
		right.add(both, 1);
		both.endBlock(sum.planes.data());
		a.render(first, left);
		b.render(second, right);
		bool matches = true;
		for (size_t i = 0; i < sum.samples.size(); ++i)
			matches = matches && test::nearlyEqual(sum.samples[i], a.samples[i] + b.samples[i], 1e-12);
		harness.expect(matches, "two moving streams equal the sum of separate LF-corrected renders");
	}
	both.resetStream(0);
	both.beginBlock(blockFrames);
	both.endBlock(sum.planes.data());
	second.beginBlock(blockFrames);
	second.endBlock(b.planes.data());
	harness.expect(std::any_of(b.samples.begin(), b.samples.end(), [](double v) { return v != 0.0; }), "missing stream drains its tail");
	harness.expect(sum.samples == b.samples, "resetting one stream preserves only the other stream's tail");
}

TEST_CASE(EngineOrchestrationTests, testSpatialGainAndCorrection)
{
	const auto layout = bed714();
	auto options = mixerOptions(1.0);
	options.gain = 0.5;
	options.bedGain = 0.25;
	options.objectGain = 0.75;
	options.applyObjectGain = true;
	ObjectMixer mixer(layout, options);
	Output output(layout);
	Packet packet(2);
	// Straight up on the four-speaker fan: g = 1/2 per speaker and
	// phi(0) = 1/2 at full strength. The static LFE is never corrected.
	packet.set(0, {1, blockFrames, 1, positionValid, 0, 1, 0, 0.5f});
	packet.set(1, {2, blockFrames, 1u << 4, 0, 0, 0, 0, 0.25f});
	output.render(mixer, packet);
	for (size_t c = 8; c < layout.size(); ++c)
		harness.expectNear(output.planes[c][blockFrames - 1], 0.5 * 0.75 * 0.5 * 0.25, 1e-12,
			"both correction buses and the dynamic gains reach the top fan");
	harness.expectEqual(output.planes[layout.lfe()][blockFrames - 1], 0.5 * 0.25 * 0.25,
		"static objects use bed gain and record gain without correction");
}

TEST_CASE(EngineOrchestrationTests, testSpatialSlotLifecycle)
{
	const auto layout = bed714();
	ObjectMixer mixer(layout, mixerOptions(0));
	Output output(layout);
	Packet packet;
	auto render = [&](double azimuth, uint32_t identity, uint32_t flags) {
		ObjectRecord record = movingObject(azimuth);
		record.identity = identity;
		record.flags = flags;
		packet.set(0, record);
		output.render(mixer, packet);
	};
	render(-90, 1, positionValid | ends);
	render(90, 2, positionValid);
	harness.expectNear(output.planes[layout.find(L"SR")][0], 1.0, 1e-9, "new identity after Ends starts at its target");
	render(-90, 2, positionValid | fresh);
	harness.expectNear(output.planes[layout.find(L"SL")][0], 1.0, 1e-9, "Fresh suppresses ramps even on the same identity");
	render(90, 2, positionValid | ends);
	render(0, 2, positionValid);
	harness.expectNear(output.planes[layout.find(L"FC")][0], 1.0, 1e-9, "Ends also frees a reused identity");
	render(-90, 3, positionValid);
	harness.expectNear(output.planes[layout.find(L"SL")][0], 1.0, 1e-9, "a changed identity alone suppresses a ramp");
	std::fill(packet.pcm.begin(), packet.pcm.end(), 0.0f);
	render(90, 3, positionValid);
	std::fill(packet.pcm.begin(), packet.pcm.end(), 1.0f);
	render(0, 3, 0);
	harness.expectNear(output.planes[layout.find(L"SR")][0], 1.0, 1e-9, "silent movement updates the cached gains");
}

TEST_CASE(EngineOrchestrationTests, testSpatialRefusals)
{
	const auto layout = bed714();
	ObjectMixer mixer(layout, mixerOptions(0));
	Output output(layout);
	Packet packet;
	packet.set(0, {1, blockFrames, 1u << 1});
	const auto* properties = packet.properties.data();
	const auto* pcm = packet.pcm.data();
	mixer.beginBlock(blockFrames);
	harness.expectFalse(mixer.addStream(2, 1, properties, pcm), "stream index at the limit is invalid");
	harness.expectFalse(mixer.addStream(0, 0, properties, pcm), "zero objects is invalid");
	harness.expectFalse(mixer.addStream(0, 161, properties, pcm), "161 objects exceed the packet limit");
	harness.expectFalse(mixer.addStream(0, 1, nullptr, pcm), "null properties are invalid");
	harness.expectFalse(mixer.addStream(0, 1, properties, nullptr), "null PCM is invalid");
	packet.add(mixer);
	harness.expectFalse(mixer.addStream(0, 1, properties, pcm), "duplicate stream is invalid");
	mixer.endBlock(output.planes.data());
	for (size_t i = 0; i < output.samples.size(); ++i)
		harness.require(output.samples[i] == (i < blockFrames ? 1.0 : 0.0), "only the accepted stream contributes");
}

TEST_CASE(EngineOrchestrationTests, testSpatialUnpositioned)
{
	const auto layout = bed714();
	ObjectMixer mixer(layout, mixerOptions(0));
	Output output(layout);
	Packet packet;
	packet.set(0, {1, blockFrames, 1});
	for (unsigned block = 1; block <= 3; ++block)
	{
		output.render(mixer, packet);
		harness.expectEqual(mixer.counters().unpositioned, uint64_t(block), "unpositioned counts once per sounding block");
		for (size_t c = 0; c < layout.size(); ++c)
		{
			for (unsigned i = 0; i < blockFrames; ++i)
				harness.require(test::nearlyEqual(output.planes[c][i], c == layout.find(L"FC") ? 1.0 : 0.0, 1e-9),
					"an unpositioned object pans to front centre");
		}
	}
	std::fill(packet.pcm.begin(), packet.pcm.end(), 0.0f);
	output.render(mixer, packet);
	harness.expectEqual(mixer.counters().unpositioned, uint64_t(3), "silent unpositioned object does not count");
	mixer.reset();
	harness.expectEqual(mixer.counters().unpositioned, uint64_t(0), "reset clears the counters");
}
