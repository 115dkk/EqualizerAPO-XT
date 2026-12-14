/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from Native Spatial Pipe (modules/native-capture), Copyright 2026 BestGreed and
	Native Spatial Pipe contributors, used under the Apache License, Version 2.0.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <cstring>
#include <vector>

#include "spatial/ObjectCapture.h"

namespace spatial_test
{
	using namespace eapo::spatial;
	inline constexpr ObjectCaptureLayout fixtureLayout{
		.entryRva = 96, .prologueSize = 4, .prologue = {1, 2, 3, 4},
		.entrySlotCount = 2, .entrySlotRva = {16, 32}, .vtableCount = 2, .vtableRva = {48, 64},
		.blockSearchStart = -128, .blockSearchEnd = -64, .blockSearchStep = 8, .maxBufferIndex = 1,
		.flagOffset = 12, .countOffset = 16, .indexOffset = 20, .descPtrOffset = 24,
		.descPropSizeOffset = 0, .descStrideOffset = 4, .propsBase = 8, .pcmBase = 16,
		.propStride = 16, .frameCountOffset = 4
	};
	inline constexpr ObjectCaptureOptions oneStream{1, 65536};

	template<class T>
	void put(uint8_t* at, T value)
	{
		std::memcpy(at, &value, sizeof(value));
	}

	struct Audio
	{
		std::vector<ObjectRecord> records;
		std::vector<float> pcm;

		void fill(uint32_t count, uint32_t frames, uint32_t seed)
		{
			records.resize(count);
			pcm.resize(size_t(count) * frames);
			for (uint32_t i = 0; i < count; ++i)
				records[i] = {seed + i, frames, i < 12 ? 1u << (i + 1) : 1u};
			for (size_t i = 0; i < pcm.size(); ++i)
				pcm[i] = static_cast<float>(seed + i + 1);
		}

		const uint8_t* properties() const
		{
			return reinterpret_cast<const uint8_t*>(records.data());
		}

		bool matches(const ObjectCapture::Block& block) const
		{
			return block.objects == records.size() && block.frames == records.front().frames
				&& std::memcmp(block.properties, properties(), records.size() * objectRecordBytes) == 0
				&& std::memcmp(block.samples, pcm.data(), pcm.size() * sizeof(float)) == 0;
		}
	};

	struct Endpoint
	{
		explicit Endpoint(uintptr_t imageBase, const ObjectCaptureLayout& layout = fixtureLayout, int offset = -96)
			: block(endpoint + offset)
		{
			put(block, imageBase + layout.vtableRva[0]);
			put(block + layout.flagOffset, uint8_t(1));
			put(block + layout.indexOffset, 0u);
			put(block + layout.descPtrOffset, desc.data());
			put(desc.data() + layout.descPropSizeOffset, 32u);
			setAudio(12, 480, 1, layout);
		}

		void setAudio(uint32_t objects, uint32_t frames, uint32_t seed, const ObjectCaptureLayout& layout = fixtureLayout)
		{
			put(block + layout.countOffset, objects);
			put(desc.data() + layout.descStrideOffset, frames * 4);
			audio.fill(objects, frames, seed);
			put(desc.data() + layout.propsBase, audio.properties());
			put(desc.data() + layout.pcmBase, audio.pcm.data());
		}

		alignas(8) std::array<uint8_t, 2048> storage{};
		uint8_t* endpoint = storage.data() + 1536;
		uint8_t* block;
		std::array<uint8_t, 96> desc{};
		Audio audio;
	};

	struct Fixture
	{
		std::array<uint8_t, 128> image{};
		uintptr_t base = reinterpret_cast<uintptr_t>(image.data());
		Endpoint input{base};
		ObjectCapture reader;

		explicit Fixture(ObjectCaptureOptions options = oneStream)
			: reader(fixtureLayout, base, options)
		{
		}

		CaptureOutcome capture()
		{
			return reader.capture(input.endpoint);
		}
	};
}
