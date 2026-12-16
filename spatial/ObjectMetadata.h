/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

#include <span>

#include "spatial/ObjectPacket.h"

namespace eapo::spatial
{
	constexpr size_t metadataRecordBytes = 20;
	constexpr uint32_t minObjectMetadataBytes = 14;
	constexpr uint32_t maxObjectMetadataBytes = 4096;

	// Translate one 20-byte record and its metadata blob. False if any part is not understood;
	// out is then unspecified and must not be used.
	bool translateMetadataObject(const uint8_t* record, std::span<const uint8_t> metadata, ObjectRecord& out) noexcept;
}
