/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once

#include "EditWire.h"

#include <algorithm>

namespace eapo::vst::editbridge
{
	struct BridgeReply
	{
		uint32_t status = 0;
		std::vector<uint8_t> payload;
	};

	inline std::optional<BridgeReply> splitBridgeReply(std::span<const uint8_t> bytes) noexcept
	{
		return editwire::detail::decodeNoThrow<BridgeReply>([&]() -> std::optional<BridgeReply> {
			editwire::detail::Reader reader(bytes);
			BridgeReply reply;
			if (!reader.getU32(reply.status))
				return std::nullopt;
			reply.payload.assign(bytes.begin() + 4, bytes.end());
			return reply;
		});
	}

	struct OpenedSession
	{
		uint64_t handle = 0;
		std::u16string name;
	};

	inline std::optional<OpenedSession> decodeOpened(std::span<const uint8_t> payload) noexcept
	{
		return editwire::detail::decodeNoThrow<OpenedSession>([&]() -> std::optional<OpenedSession> {
			editwire::detail::Reader reader(payload);
			OpenedSession opened;
			if (!reader.getU64(opened.handle) || !reader.getRawString(opened.name))
				return std::nullopt;
			return opened;
		});
	}

	inline bool listedOnPhone(uint32_t flags) noexcept
	{
		return (flags & editwire::parameterFlagHidden) == 0;
	}

	inline bool writableOnPhone(uint32_t flags) noexcept
	{
		return (flags & editwire::parameterFlagWritable) != 0
			&& (flags & editwire::parameterFlagReadOnly) == 0;
	}

	inline std::u16string firstLine(std::u16string_view message, size_t maxUnits = 160)
	{
		message = message.substr(0, message.find_first_of(u"\r\n"));
		const size_t start = message.find_first_not_of(u" \t\v\f");
		if (start == std::u16string_view::npos)
			message = u"The plug-in did not answer.";
		else
			message = message.substr(start, message.find_last_not_of(u" \t\v\f") - start + 1);
		// Even a zero limit must produce a nonempty diagnostic.
		return std::u16string(message.substr(0, std::max(size_t{1}, maxUnits)));
	}
}
