/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	Derived from Native Spatial Pipe (modules/native-capture), Copyright 2026 BestGreed and
	Native Spatial Pipe contributors, used under the Apache License, Version 2.0.
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace eapo::spatial
{
	// All offsets belong to one build. Never infer missing values at run time.
	struct ObjectCaptureLayout
	{
		static constexpr size_t maxPrologue = 32;
		static constexpr size_t maxVtables = 4;
		static constexpr size_t maxEntrySlots = 4;

		uint32_t entryRva = 0; // Endpoint input-data accessor.
		uint32_t prologueSize = 0;
		std::array<uint8_t, maxPrologue> prologue{};
		uint32_t entrySlotCount = 0;
		std::array<uint32_t, maxEntrySlots> entrySlotRva{};
		uint32_t vtableCount = 0;
		std::array<uint32_t, maxVtables> vtableRva{};

		int32_t blockSearchStart = 0; // Inclusive, relative to the endpoint.
		int32_t blockSearchEnd = 0;
		uint32_t blockSearchStep = 8;
		uint32_t maxBufferIndex = 0;

		uint32_t flagOffset = 0; // Relative to the block.
		uint32_t countOffset = 0;
		uint32_t indexOffset = 0;
		uint32_t descPtrOffset = 0;
		uint32_t descPropSizeOffset = 0; // Relative to the descriptor.
		uint32_t descMetadataSizeOffset = 0;
		uint32_t descStrideOffset = 0;
		uint32_t propsBase = 0;
		uint32_t metadataBase = 0; // Zero if this build has no metadata shape.
		uint32_t pcmBase = 0;
		uint32_t propStride = 0;
		uint32_t frameCountOffset = 0; // Within one 32-byte property record.
	};

	bool isUsable(const ObjectCaptureLayout& layout) noexcept;
	// Check bounds, prologue and every accessor slot in a mapped image.
	bool matchesImage(const ObjectCaptureLayout& layout, const uint8_t* base, size_t size) noexcept;
	std::span<const ObjectCaptureLayout> knownObjectCaptureLayouts() noexcept;
}
