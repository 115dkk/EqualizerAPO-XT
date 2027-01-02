/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later

	Portable wire definitions for a parameter-edit session with the Windows
	engine host. The pipe carries little-endian frames; no native pointer,
	wchar_t or size_t crosses it.
*/

#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "text/WideString.h"

namespace eapo::vst::editwire
{
	inline constexpr uint32_t editProtocolVersion = 1;
	inline constexpr uint32_t maxEditPayload = 64u << 20;
	inline constexpr size_t frameHeaderBytes = 8;

	enum class RequestKind : uint32_t
	{
		Hello = 1,
		Open = 2,
		List = 3,
		Set = 4,
		Read = 5,
		Close = 6,
		// A host without panel support answers these with BadRequest and keeps
		// the session, so they need no new protocol version.
		PanelOpen = 7,
		PanelExchange = 8,
		PanelClose = 9,
		// Older clients treat a status above Unsupported as a broken connection.
		EnableExtendedStatus = 10
	};

	enum class ReplyStatus : uint32_t
	{
		Ok = 0,
		BadRequest = 1,
		NotOpen = 2,
		PluginFailed = 3,
		Unsupported = 4,
		EditorBusy = 5,
		HostFailed = 6
	};

	inline constexpr uint32_t parameterFlagWritable = 1u << 0;
	inline constexpr uint32_t parameterFlagReadOnly = 1u << 1;
	inline constexpr uint32_t parameterFlagHidden = 1u << 2;

	inline constexpr double minPanelScale = 0.5;
	inline constexpr double maxPanelScale = 4.0;
	// PanelOpen reports the size the editor asked for, which can be more than a
	// picture holds: the client then opens it again at a smaller scale.
	inline constexpr uint32_t maxPanelSide = 8192;
	// A whole canvas of this size fits maxEditPayload.
	inline constexpr uint32_t maxPanelCanvasWidth = 4096;
	inline constexpr uint32_t maxPanelCanvasHeight = 4000;
	inline constexpr uint32_t maxPanelWaitMs = 250;
	inline constexpr uint32_t maxPanelInputs = 256;

	struct FrameHeader
	{
		uint32_t kindOrStatus = 0;
		uint32_t bytes = 0;
	};

	struct Frame
	{
		uint32_t kindOrStatus = 0;
		std::vector<uint8_t> payload;
	};

	struct OpenRequest
	{
		double sampleRate = 0.0;
		uint32_t channels = 0;
		uint32_t reserved = 0;
		std::u16string parameters;
	};

	struct Parameter
	{
		uint32_t id = 0;
		uint32_t flags = 0;
		double value = 0.0;
		std::u16string name;
		std::u16string unit;
		std::u16string display;

		bool operator==(const Parameter&) const = default;
	};

	struct SetRequest
	{
		uint32_t id = 0;
		double value = 0.0;
	};

	struct SetReply
	{
		double value = 0.0;
		std::u16string display;
	};

	struct PanelOpenRequest
	{
		double scale = 1.0;
	};

	// The editor's size in physical pixels.
	struct PanelSize
	{
		uint32_t width = 0;
		uint32_t height = 0;
	};

	enum class PanelInputType : uint32_t
	{
		PointerMove = 1,
		PointerDown = 2,
		PointerUp = 3,
		Wheel = 4,
		KeyDown = 5,
		KeyUp = 6,
		Text = 7
	};

	struct PanelInput
	{
		PanelInputType type = PanelInputType::PointerMove;
		// Canvas pixels. A drag may leave the canvas on any side.
		int32_t x = 0;
		int32_t y = 0;
		// PointerDown and PointerUp: 0 left, 1 right. Wheel: 120 per notch.
		// KeyDown and KeyUp: virtual key. Text: one UTF-16 unit. PointerMove: 0.
		int32_t value = 0;

		bool operator==(const PanelInput&) const = default;
	};

	struct PanelExchangeRequest
	{
		uint32_t waitMs = 0;
		// The last frame number received; any other value asks for a whole canvas.
		uint64_t knownFrame = 0;
		std::vector<PanelInput> inputs;
	};

	struct PanelExchangeReply
	{
		uint32_t width = 0;
		uint32_t height = 0;
		uint64_t frame = 0;
		// Counts edits made in the plug-in's editor and wraps around.
		uint32_t edits = 0;
		int32_t left = 0;
		int32_t top = 0;
		uint32_t dirtyWidth = 0;
		uint32_t dirtyHeight = 0;
		// dirtyWidth * dirtyHeight pixels as B,G,R,255, rows top down.
		std::vector<uint8_t> pixels;
	};

	inline std::u16string wideToUtf16(std::wstring_view value)
	{
		std::u16string result;
		result.reserve(value.size());
		for (wchar_t wide : value)
		{
			char32_t codePoint = static_cast<char32_t>(wide);
			if constexpr (sizeof(wchar_t) == 2)
			{
				result.push_back(static_cast<char16_t>(wide));
				continue;
			}
			if (codePoint > 0x10ffff || (codePoint >= 0xd800 && codePoint <= 0xdfff))
				codePoint = 0xfffd;
			if (codePoint <= 0xffff)
				result.push_back(static_cast<char16_t>(codePoint));
			else
			{
				codePoint -= 0x10000;
				result.push_back(static_cast<char16_t>(0xd800 + (codePoint >> 10)));
				result.push_back(static_cast<char16_t>(0xdc00 + (codePoint & 0x3ff)));
			}
		}
		return result;
	}

	inline std::wstring utf16ToWide(std::u16string_view value)
	{
		if constexpr (sizeof(wchar_t) == 2)
			return std::wstring(value.begin(), value.end());
		std::string bytes;
		bytes.reserve(value.size() * 2);
		for (char16_t unit : value)
		{
			bytes.push_back(static_cast<char>(unit));
			bytes.push_back(static_cast<char>(unit >> 8));
		}
		return text::fromUtf16Le(bytes);
	}

	inline std::string wireTextToUtf8(std::u16string_view value)
	{
		return text::toUtf8(utf16ToWide(value));
	}

	namespace detail
	{
		class Writer
		{
		public:
			bool putU16(uint16_t value)
			{
				if (!canAppend(2))
					return false;
				bytes_.push_back(static_cast<uint8_t>(value));
				bytes_.push_back(static_cast<uint8_t>(value >> 8));
				return true;
			}

			bool putU32(uint32_t value)
			{
				if (!canAppend(4))
					return false;
				for (unsigned shift = 0; shift < 32; shift += 8)
					bytes_.push_back(static_cast<uint8_t>(value >> shift));
				return true;
			}

			bool putU64(uint64_t value)
			{
				if (!canAppend(8))
					return false;
				for (unsigned shift = 0; shift < 64; shift += 8)
					bytes_.push_back(static_cast<uint8_t>(value >> shift));
				return true;
			}

			bool putDouble(double value)
			{
				return putU64(std::bit_cast<uint64_t>(value));
			}

			bool putString(std::u16string_view value)
			{
				if (value.size() > (std::numeric_limits<uint16_t>::max)()
					|| !putU16(static_cast<uint16_t>(value.size())))
					return false;
				return putRawString(value);
			}

			bool putRawString(std::u16string_view value)
			{
				if (value.size() > maxEditPayload / 2 || !canAppend(value.size() * 2))
					return false;
				for (char16_t character : value)
				{
					const uint16_t unit = static_cast<uint16_t>(character);
					bytes_.push_back(static_cast<uint8_t>(unit));
					bytes_.push_back(static_cast<uint8_t>(unit >> 8));
				}
				return true;
			}

			bool putBytes(std::span<const uint8_t> value)
			{
				if (!canAppend(value.size()))
					return false;
				bytes_.insert(bytes_.end(), value.begin(), value.end());
				return true;
			}

			std::vector<uint8_t> take() { return std::move(bytes_); }

		private:
			bool canAppend(size_t count) const
			{
				return count <= maxEditPayload && bytes_.size() <= maxEditPayload - count;
			}

			std::vector<uint8_t> bytes_;
		};

		class Reader
		{
		public:
			explicit Reader(std::span<const uint8_t> bytes) : bytes_(bytes) {}

			bool getU16(uint16_t& value)
			{
				if (remaining() < 2)
					return false;
				value = static_cast<uint16_t>(bytes_[offset_])
					| static_cast<uint16_t>(static_cast<uint16_t>(bytes_[offset_ + 1]) << 8);
				offset_ += 2;
				return true;
			}

			bool getU32(uint32_t& value)
			{
				if (remaining() < 4)
					return false;
				value = 0;
				for (unsigned byte = 0; byte < 4; ++byte)
					value |= static_cast<uint32_t>(bytes_[offset_ + byte]) << (byte * 8);
				offset_ += 4;
				return true;
			}

			bool getU64(uint64_t& value)
			{
				if (remaining() < 8)
					return false;
				value = 0;
				for (unsigned byte = 0; byte < 8; ++byte)
					value |= static_cast<uint64_t>(bytes_[offset_ + byte]) << (byte * 8);
				offset_ += 8;
				return true;
			}

			bool getDouble(double& value)
			{
				uint64_t bits = 0;
				if (!getU64(bits))
					return false;
				value = std::bit_cast<double>(bits);
				return true;
			}

			bool getString(std::u16string& value)
			{
				uint16_t units = 0;
				if (!getU16(units) || remaining() < static_cast<size_t>(units) * 2)
					return false;
				value.resize(units);
				for (size_t index = 0; index < units; ++index)
				{
					value[index] = static_cast<char16_t>(bytes_[offset_])
						| static_cast<char16_t>(static_cast<uint16_t>(bytes_[offset_ + 1]) << 8);
					offset_ += 2;
				}
				return true;
			}

			bool getRawString(std::u16string& value)
			{
				if ((remaining() & 1u) != 0)
					return false;
				const size_t units = remaining() / 2;
				value.resize(units);
				for (size_t index = 0; index < units; ++index)
				{
					value[index] = static_cast<char16_t>(bytes_[offset_])
						| static_cast<char16_t>(static_cast<uint16_t>(bytes_[offset_ + 1]) << 8);
					offset_ += 2;
				}
				return true;
			}

			bool getBytes(size_t count, std::vector<uint8_t>& value)
			{
				if (remaining() < count)
					return false;
				const auto source = bytes_.subspan(offset_, count);
				value.assign(source.begin(), source.end());
				offset_ += count;
				return true;
			}

			size_t remaining() const { return bytes_.size() - offset_; }
			bool empty() const { return offset_ == bytes_.size(); }

		private:
			std::span<const uint8_t> bytes_;
			size_t offset_ = 0;
		};

		template<typename Value, typename Decode>
		std::optional<Value> decodeNoThrow(Decode&& decode) noexcept
		{
			try
			{
				return decode();
			}
			catch (...)
			{
				return std::nullopt;
			}
		}

		template<typename Encode>
		std::optional<std::vector<uint8_t>> encodeNoThrow(Encode&& encode) noexcept
		{
			try
			{
				Writer writer;
				if (!encode(writer))
					return std::nullopt;
				return writer.take();
			}
			catch (...)
			{
				return std::nullopt;
			}
		}
	}

	inline bool validPanelSide(uint32_t value) noexcept
	{
		return value >= 1 && value <= maxPanelSide;
	}

	// Whether a picture holds all of it.
	inline bool validPanelSize(PanelSize size) noexcept
	{
		return size.width >= 1 && size.width <= maxPanelCanvasWidth
			&& size.height >= 1 && size.height <= maxPanelCanvasHeight;
	}

	inline bool validPanelInput(const PanelInput& input) noexcept
	{
		switch (input.type)
		{
		case PanelInputType::PointerMove:
			return input.value == 0;
		case PanelInputType::PointerDown:
		case PanelInputType::PointerUp:
			return input.value == 0 || input.value == 1;
		case PanelInputType::Wheel:
			// A wheel message carries its delta in 16 bits.
			return input.value >= -32768 && input.value <= 32767;
		case PanelInputType::KeyDown:
		case PanelInputType::KeyUp:
			return input.value >= 1 && input.value <= 254;
		case PanelInputType::Text:
			return input.value >= 0 && input.value <= 0xffff;
		}
		return false;
	}

	inline bool validPanelReply(const PanelExchangeReply& reply) noexcept
	{
		if (!validPanelSize({reply.width, reply.height})
			|| (reply.dirtyWidth == 0) != (reply.dirtyHeight == 0)
			|| reply.left < 0 || reply.top < 0)
			return false;
		// Each value is at most 32 bits, so none of these sums wraps.
		return uint64_t{static_cast<uint32_t>(reply.left)} + reply.dirtyWidth <= reply.width
			&& uint64_t{static_cast<uint32_t>(reply.top)} + reply.dirtyHeight <= reply.height
			&& (reply.dirtyWidth == 0 || reply.frame != 0);
	}

	inline std::optional<std::vector<uint8_t>> encodeFrame(
		uint32_t kindOrStatus, std::span<const uint8_t> payload) noexcept
	{
		if (payload.size() > maxEditPayload)
			return std::nullopt;
		try
		{
			std::vector<uint8_t> bytes;
			bytes.reserve(frameHeaderBytes + payload.size());
			for (unsigned shift = 0; shift < 32; shift += 8)
				bytes.push_back(static_cast<uint8_t>(kindOrStatus >> shift));
			const uint32_t payloadBytes = static_cast<uint32_t>(payload.size());
			for (unsigned shift = 0; shift < 32; shift += 8)
				bytes.push_back(static_cast<uint8_t>(payloadBytes >> shift));
			bytes.insert(bytes.end(), payload.begin(), payload.end());
			return bytes;
		}
		catch (...)
		{
			return std::nullopt;
		}
	}

	inline std::optional<FrameHeader> decodeFrameHeader(std::span<const uint8_t> bytes) noexcept
	{
		return detail::decodeNoThrow<FrameHeader>([&]() -> std::optional<FrameHeader> {
			if (bytes.size() != frameHeaderBytes)
				return std::nullopt;
			detail::Reader reader(bytes);
			FrameHeader header;
			if (!reader.getU32(header.kindOrStatus) || !reader.getU32(header.bytes)
				|| !reader.empty() || header.bytes > maxEditPayload)
				return std::nullopt;
			return header;
		});
	}

	inline std::optional<Frame> decodeFrame(std::span<const uint8_t> bytes) noexcept
	{
		return detail::decodeNoThrow<Frame>([&]() -> std::optional<Frame> {
			if (bytes.size() < frameHeaderBytes)
				return std::nullopt;
			const auto header = decodeFrameHeader(bytes.first(frameHeaderBytes));
			if (!header || bytes.size() != frameHeaderBytes + header->bytes)
				return std::nullopt;
			Frame frame;
			frame.kindOrStatus = header->kindOrStatus;
			frame.payload.assign(bytes.begin() + frameHeaderBytes, bytes.end());
			return frame;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodeHelloRequest(
		uint32_t version = editProtocolVersion) noexcept
	{
		return detail::encodeNoThrow([&](detail::Writer& writer) { return writer.putU32(version); });
	}

	inline std::optional<uint32_t> decodeHelloRequest(std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<uint32_t>([&]() -> std::optional<uint32_t> {
			detail::Reader reader(payload);
			uint32_t version = 0;
			if (!reader.getU32(version) || !reader.empty())
				return std::nullopt;
			return version;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodeHelloReply(
		uint32_t version = editProtocolVersion) noexcept
	{
		return encodeHelloRequest(version);
	}

	inline std::optional<uint32_t> decodeHelloReply(std::span<const uint8_t> payload) noexcept
	{
		return decodeHelloRequest(payload);
	}

	inline std::optional<std::vector<uint8_t>> encodeOpenRequest(const OpenRequest& request) noexcept
	{
		return detail::encodeNoThrow([&](detail::Writer& writer) {
			return writer.putDouble(request.sampleRate)
				&& writer.putU32(request.channels)
				&& writer.putU32(request.reserved)
				&& writer.putRawString(request.parameters);
		});
	}

	inline std::optional<OpenRequest> decodeOpenRequest(std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<OpenRequest>([&]() -> std::optional<OpenRequest> {
			detail::Reader reader(payload);
			OpenRequest request;
			if (!reader.getDouble(request.sampleRate)
				|| !reader.getU32(request.channels)
				|| !reader.getU32(request.reserved)
				|| !reader.getRawString(request.parameters)
				|| !reader.empty())
				return std::nullopt;
			return request;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodeText(std::u16string_view text) noexcept
	{
		return detail::encodeNoThrow([&](detail::Writer& writer) { return writer.putRawString(text); });
	}

	inline std::optional<std::u16string> decodeText(std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<std::u16string>([&]() -> std::optional<std::u16string> {
			detail::Reader reader(payload);
			std::u16string text;
			if (!reader.getRawString(text) || !reader.empty())
				return std::nullopt;
			return text;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodeOpenReply(std::u16string_view name) noexcept
	{
		return encodeText(name);
	}

	inline std::optional<std::u16string> decodeOpenReply(std::span<const uint8_t> payload) noexcept
	{
		return decodeText(payload);
	}

	inline std::optional<std::vector<uint8_t>> encodeEmptyPayload() noexcept
	{
		return std::vector<uint8_t>();
	}

	inline bool decodeEmptyPayload(std::span<const uint8_t> payload) noexcept
	{
		return payload.empty();
	}

	inline std::optional<std::vector<uint8_t>> encodeListRequest() noexcept { return encodeEmptyPayload(); }
	inline bool decodeListRequest(std::span<const uint8_t> payload) noexcept { return decodeEmptyPayload(payload); }

	inline std::optional<std::vector<uint8_t>> encodeListReply(
		std::span<const Parameter> parameters) noexcept
	{
		if (parameters.size() > (std::numeric_limits<uint32_t>::max)())
			return std::nullopt;
		return detail::encodeNoThrow([&](detail::Writer& writer) {
			if (!writer.putU32(static_cast<uint32_t>(parameters.size())))
				return false;
			for (const Parameter& parameter : parameters)
			{
				if (!writer.putU32(parameter.id) || !writer.putU32(parameter.flags)
					|| !writer.putDouble(parameter.value) || !writer.putString(parameter.name)
					|| !writer.putString(parameter.unit) || !writer.putString(parameter.display))
					return false;
			}
			return true;
		});
	}

	inline std::optional<std::vector<Parameter>> decodeListReply(
		std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<std::vector<Parameter>>([&]() -> std::optional<std::vector<Parameter>> {
			detail::Reader reader(payload);
			uint32_t count = 0;
			if (!reader.getU32(count) || count > reader.remaining() / 22)
				return std::nullopt;
			std::vector<Parameter> parameters;
			parameters.reserve(count);
			for (uint32_t index = 0; index < count; ++index)
			{
				Parameter parameter;
				if (!reader.getU32(parameter.id) || !reader.getU32(parameter.flags)
					|| !reader.getDouble(parameter.value) || !reader.getString(parameter.name)
					|| !reader.getString(parameter.unit) || !reader.getString(parameter.display))
					return std::nullopt;
				parameters.push_back(std::move(parameter));
			}
			if (!reader.empty())
				return std::nullopt;
			return parameters;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodeSetRequest(const SetRequest& request) noexcept
	{
		return detail::encodeNoThrow([&](detail::Writer& writer) {
			return writer.putU32(request.id) && writer.putDouble(request.value);
		});
	}

	inline std::optional<SetRequest> decodeSetRequest(std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<SetRequest>([&]() -> std::optional<SetRequest> {
			detail::Reader reader(payload);
			SetRequest request;
			if (!reader.getU32(request.id) || !reader.getDouble(request.value) || !reader.empty())
				return std::nullopt;
			return request;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodeSetReply(const SetReply& reply) noexcept
	{
		return detail::encodeNoThrow([&](detail::Writer& writer) {
			return writer.putDouble(reply.value) && writer.putString(reply.display);
		});
	}

	inline std::optional<SetReply> decodeSetReply(std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<SetReply>([&]() -> std::optional<SetReply> {
			detail::Reader reader(payload);
			SetReply reply;
			if (!reader.getDouble(reply.value) || !reader.getString(reply.display) || !reader.empty())
				return std::nullopt;
			return reply;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodeReadRequest() noexcept { return encodeEmptyPayload(); }
	inline bool decodeReadRequest(std::span<const uint8_t> payload) noexcept { return decodeEmptyPayload(payload); }
	inline std::optional<std::vector<uint8_t>> encodeReadReply(std::u16string_view body) noexcept { return encodeText(body); }
	inline std::optional<std::u16string> decodeReadReply(std::span<const uint8_t> payload) noexcept { return decodeText(payload); }
	inline std::optional<std::vector<uint8_t>> encodeCloseRequest() noexcept { return encodeEmptyPayload(); }
	inline bool decodeCloseRequest(std::span<const uint8_t> payload) noexcept { return decodeEmptyPayload(payload); }
	inline std::optional<std::vector<uint8_t>> encodeCloseReply() noexcept { return encodeEmptyPayload(); }
	inline bool decodeCloseReply(std::span<const uint8_t> payload) noexcept { return decodeEmptyPayload(payload); }

	inline std::optional<std::vector<uint8_t>> encodePanelOpenRequest(const PanelOpenRequest& request) noexcept
	{
		// The comparison is false for a NaN.
		if (!(request.scale >= minPanelScale && request.scale <= maxPanelScale))
			return std::nullopt;
		return detail::encodeNoThrow([&](detail::Writer& writer) { return writer.putDouble(request.scale); });
	}

	inline std::optional<PanelOpenRequest> decodePanelOpenRequest(std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<PanelOpenRequest>([&]() -> std::optional<PanelOpenRequest> {
			detail::Reader reader(payload);
			PanelOpenRequest request;
			if (!reader.getDouble(request.scale) || !reader.empty()
				|| !(request.scale >= minPanelScale && request.scale <= maxPanelScale))
				return std::nullopt;
			return request;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodePanelOpenReply(const PanelSize& size) noexcept
	{
		if (!validPanelSide(size.width) || !validPanelSide(size.height))
			return std::nullopt;
		return detail::encodeNoThrow([&](detail::Writer& writer) {
			return writer.putU32(size.width) && writer.putU32(size.height);
		});
	}

	inline std::optional<PanelSize> decodePanelOpenReply(std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<PanelSize>([&]() -> std::optional<PanelSize> {
			detail::Reader reader(payload);
			PanelSize size;
			if (!reader.getU32(size.width) || !reader.getU32(size.height) || !reader.empty()
				|| !validPanelSide(size.width) || !validPanelSide(size.height))
				return std::nullopt;
			return size;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodePanelExchangeRequest(
		const PanelExchangeRequest& request) noexcept
	{
		if (request.waitMs > maxPanelWaitMs || request.inputs.size() > maxPanelInputs)
			return std::nullopt;
		return detail::encodeNoThrow([&](detail::Writer& writer) {
			if (!writer.putU32(request.waitMs) || !writer.putU64(request.knownFrame)
				|| !writer.putU32(static_cast<uint32_t>(request.inputs.size())))
				return false;
			for (const PanelInput& input : request.inputs)
			{
				if (!validPanelInput(input) || !writer.putU32(static_cast<uint32_t>(input.type))
					|| !writer.putU32(static_cast<uint32_t>(input.x))
					|| !writer.putU32(static_cast<uint32_t>(input.y))
					|| !writer.putU32(static_cast<uint32_t>(input.value)))
					return false;
			}
			return true;
		});
	}

	inline std::optional<PanelExchangeRequest> decodePanelExchangeRequest(
		std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<PanelExchangeRequest>([&]() -> std::optional<PanelExchangeRequest> {
			detail::Reader reader(payload);
			PanelExchangeRequest request;
			uint32_t count = 0;
			if (!reader.getU32(request.waitMs) || !reader.getU64(request.knownFrame) || !reader.getU32(count)
				|| request.waitMs > maxPanelWaitMs || count > maxPanelInputs)
				return std::nullopt;
			request.inputs.reserve(count);
			for (uint32_t index = 0; index < count; ++index)
			{
				uint32_t type = 0, x = 0, y = 0, value = 0;
				if (!reader.getU32(type) || !reader.getU32(x) || !reader.getU32(y) || !reader.getU32(value))
					return std::nullopt;
				const PanelInput input{static_cast<PanelInputType>(type), static_cast<int32_t>(x),
					static_cast<int32_t>(y), static_cast<int32_t>(value)};
				if (!validPanelInput(input))
					return std::nullopt;
				request.inputs.push_back(input);
			}
			if (!reader.empty())
				return std::nullopt;
			return request;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodePanelExchangeReply(
		const PanelExchangeReply& reply) noexcept
	{
		if (!validPanelReply(reply)
			|| reply.pixels.size() != static_cast<size_t>(reply.dirtyWidth) * reply.dirtyHeight * 4)
			return std::nullopt;
		return detail::encodeNoThrow([&](detail::Writer& writer) {
			return writer.putU32(reply.width) && writer.putU32(reply.height)
				&& writer.putU64(reply.frame) && writer.putU32(reply.edits)
				&& writer.putU32(static_cast<uint32_t>(reply.left))
				&& writer.putU32(static_cast<uint32_t>(reply.top))
				&& writer.putU32(reply.dirtyWidth) && writer.putU32(reply.dirtyHeight)
				&& writer.putBytes(reply.pixels);
		});
	}

	inline std::optional<PanelExchangeReply> decodePanelExchangeReply(
		std::span<const uint8_t> payload) noexcept
	{
		return detail::decodeNoThrow<PanelExchangeReply>([&]() -> std::optional<PanelExchangeReply> {
			detail::Reader reader(payload);
			PanelExchangeReply reply;
			uint32_t left = 0, top = 0;
			if (!reader.getU32(reply.width) || !reader.getU32(reply.height) || !reader.getU64(reply.frame)
				|| !reader.getU32(reply.edits) || !reader.getU32(left) || !reader.getU32(top)
				|| !reader.getU32(reply.dirtyWidth) || !reader.getU32(reply.dirtyHeight))
				return std::nullopt;
			reply.left = static_cast<int32_t>(left);
			reply.top = static_cast<int32_t>(top);
			if (!validPanelReply(reply)
				|| !reader.getBytes(static_cast<size_t>(reply.dirtyWidth) * reply.dirtyHeight * 4, reply.pixels)
				|| !reader.empty())
				return std::nullopt;
			return reply;
		});
	}

	inline std::optional<std::vector<uint8_t>> encodePanelCloseRequest() noexcept { return encodeEmptyPayload(); }
	inline bool decodePanelCloseRequest(std::span<const uint8_t> payload) noexcept { return decodeEmptyPayload(payload); }
	inline std::optional<std::vector<uint8_t>> encodePanelCloseReply() noexcept { return encodeEmptyPayload(); }
	inline bool decodePanelCloseReply(std::span<const uint8_t> payload) noexcept { return decodeEmptyPayload(payload); }

	inline std::optional<std::vector<uint8_t>> encodeFailure(std::u16string_view message) noexcept { return encodeText(message); }
	inline std::optional<std::u16string> decodeFailure(std::span<const uint8_t> payload) noexcept { return decodeText(payload); }
}
