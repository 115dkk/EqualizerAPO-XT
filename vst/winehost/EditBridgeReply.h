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

	// The canvas did not fit the shared picture and nothing was copied into it.
	inline constexpr uint32_t panelPictureMissed = 1u << 0;

	// A PanelExchange reply without its pixels. The changed rows are in the
	// picture both processes map: the canvas, rows tightly packed from offset 0.
	struct PanelUpdate
	{
		uint32_t width = 0;
		uint32_t height = 0;
		uint64_t frame = 0;
		uint32_t edits = 0;
		int32_t left = 0;
		int32_t top = 0;
		uint32_t dirtyWidth = 0;
		uint32_t dirtyHeight = 0;
		uint32_t flags = 0;

		bool operator==(const PanelUpdate&) const = default;
	};

	inline bool validPanelUpdate(const PanelUpdate& update) noexcept
	{
		editwire::PanelExchangeReply reply;
		reply.width = update.width;
		reply.height = update.height;
		reply.frame = update.frame;
		reply.left = update.left;
		reply.top = update.top;
		reply.dirtyWidth = update.dirtyWidth;
		reply.dirtyHeight = update.dirtyHeight;
		return editwire::validPanelReply(reply) && (update.flags & ~panelPictureMissed) == 0;
	}

	inline bool panelPictureFits(uint32_t width, uint32_t height, size_t capacity) noexcept
	{
		// Divide, so that no product of the sizes can wrap.
		return width != 0 && height <= capacity / 4 / width;
	}

	inline std::optional<std::vector<uint8_t>> encodePanelUpdate(const PanelUpdate& update) noexcept
	{
		if (!validPanelUpdate(update))
			return std::nullopt;
		return editwire::detail::encodeNoThrow([&](editwire::detail::Writer& writer) {
			return writer.putU32(update.width) && writer.putU32(update.height)
				&& writer.putU64(update.frame) && writer.putU32(update.edits)
				&& writer.putU32(static_cast<uint32_t>(update.left))
				&& writer.putU32(static_cast<uint32_t>(update.top))
				&& writer.putU32(update.dirtyWidth) && writer.putU32(update.dirtyHeight)
				&& writer.putU32(update.flags);
		});
	}

	inline std::optional<PanelUpdate> decodePanelUpdate(std::span<const uint8_t> payload) noexcept
	{
		editwire::detail::Reader reader(payload);
		PanelUpdate update;
		uint32_t left = 0, top = 0;
		if (!reader.getU32(update.width) || !reader.getU32(update.height) || !reader.getU64(update.frame)
			|| !reader.getU32(update.edits) || !reader.getU32(left) || !reader.getU32(top)
			|| !reader.getU32(update.dirtyWidth) || !reader.getU32(update.dirtyHeight)
			|| !reader.getU32(update.flags) || !reader.empty())
			return std::nullopt;
		update.left = static_cast<int32_t>(left);
		update.top = static_cast<int32_t>(top);
		if (!validPanelUpdate(update))
			return std::nullopt;
		return update;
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
