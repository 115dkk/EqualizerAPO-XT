/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	The number of EQ ASIO Loopback pairs is shared by all of a user's
	entries. The Editor writes it and each new wrapper reads it once.
*/

#pragma once

#include <algorithm>

#include "services/registry/IRegistry.h"
#include "services/registry/RegistryPaths.h"

namespace eapo::asio::LoopbackChannels
{
	inline constexpr unsigned maxLoopbackChannels = 8;
	inline constexpr wchar_t key[] = USER_REGPATH L"\\ASIO";
	inline constexpr wchar_t value[] = L"LoopbackChannels";

	// Missing, unreadable or malformed: leave the device's channel list alone.
	inline unsigned read(const IRegistry& registry) noexcept
	{
		try
		{
			return (std::min)(static_cast<unsigned>(registry.readDWORDValue(key, value)), maxLoopbackChannels);
		}
		catch (...)
		{
			return 0;
		}
	}

	// Creates the user's ASIO key. Throws RegistryError like every registry write.
	inline void write(IRegistry& registry, unsigned count)
	{
		registry.createKey(key);
		registry.writeDWORDValue(key, value, (std::min)(count, maxLoopbackChannels));
	}
}
