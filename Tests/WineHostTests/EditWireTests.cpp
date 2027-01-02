/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../TestHarness.h"
#include "vst/winehost/EditWire.h"
#include "vst/winehost/EditBridgeReply.h"

#include <bit>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

size_t AlignedMemory::allocationCountForTesting() noexcept { return 0; }
size_t AlignedMemory::freeCountForTesting() noexcept { return 0; }

namespace
{
using namespace eapo::vst::editwire;

TEST_CASE(EditWireTests, frameAndHandshakeRoundTrips)
{
	const auto hello = encodeHelloRequest();
	harness.require(hello.has_value(), "Hello request encodes");
	harness.expectEqual(hello->size(), size_t{4}, "Hello payload has one fixed-width field");
	harness.expect((*hello)[0] == 1 && (*hello)[1] == 0 && (*hello)[2] == 0 && (*hello)[3] == 0,
		"Hello version is little-endian");
	harness.expectEqual(decodeHelloRequest(*hello).value_or(0), editProtocolVersion,
		"Hello request decodes");

	const auto bytes = encodeFrame(static_cast<uint32_t>(RequestKind::Hello), *hello);
	harness.require(bytes.has_value(), "Hello frame encodes");
	harness.expectEqual(bytes->size(), frameHeaderBytes + hello->size(), "frame carries its header and payload");
	harness.expect((*bytes)[0] == 1 && (*bytes)[4] == 4, "frame header is little-endian");
	const auto frame = decodeFrame(*bytes);
	harness.require(frame.has_value(), "complete frame decodes");
	harness.expectEqual(frame->kindOrStatus, static_cast<uint32_t>(RequestKind::Hello), "frame kind round-trips");
	harness.expect(frame->payload == *hello, "frame payload round-trips");

	const auto reply = encodeHelloReply(7);
	harness.require(reply.has_value(), "Hello reply encodes");
	harness.expectEqual(decodeHelloReply(*reply).value_or(0), uint32_t{7}, "Hello reply version round-trips");
}

TEST_CASE(EditWireTests, openAndTextMessagesRoundTrip)
{
	OpenRequest request;
	request.sampleRate = 48000.25;
	request.channels = 8;
	request.parameters = u"Library C:\\VST\\공간 플러그인.vst3 ChunkData \"QUJDRA==\"";
	const auto encoded = encodeOpenRequest(request);
	harness.require(encoded.has_value(), "Open request encodes");
	const auto decoded = decodeOpenRequest(*encoded);
	harness.require(decoded.has_value(), "Open request decodes");
	harness.expect(std::bit_cast<uint64_t>(decoded->sampleRate) == std::bit_cast<uint64_t>(request.sampleRate),
		"Open sample rate keeps its exact double bits");
	harness.expect(decoded->channels == request.channels && decoded->reserved == 0
		&& decoded->parameters == request.parameters, "Open fixed fields and UTF-16 text round-trip");

	const std::u16string name = u"시험 VST";
	const auto openReply = encodeOpenReply(name);
	harness.require(openReply.has_value(), "Open reply encodes");
	harness.expect(decodeOpenReply(*openReply) == name, "Open reply UTF-16 text round-trips");
	const auto readReply = encodeReadReply(u" Input Stereo Output Stereo ChunkData \"QQ==\"");
	harness.require(readReply.has_value(), "Read reply encodes");
	harness.expect(decodeReadReply(*readReply) == u" Input Stereo Output Stereo ChunkData \"QQ==\"",
		"Read body round-trips");
	const auto failure = encodeFailure(u"plug-in failed");
	harness.require(failure.has_value(), "failure text encodes");
	harness.expect(decodeFailure(*failure) == u"plug-in failed", "failure text round-trips");
}

TEST_CASE(EditWireTests, listAndSetMessagesRoundTrip)
{
	std::vector<Parameter> parameters = {
		{100, 1, 0.375, u"Gain", u"dB", u"-8.52 dB"},
		{101, 6, 0.25, u"Meter", u"", u"0.25"}
	};
	const auto list = encodeListReply(parameters);
	harness.require(list.has_value(), "List reply encodes");
	const auto listed = decodeListReply(*list);
	harness.require(listed.has_value(), "List reply decodes");
	harness.expect(*listed == parameters, "parameter ids, flags, values and strings round-trip");

	SetRequest request{100, 0.625};
	const auto setRequest = encodeSetRequest(request);
	harness.require(setRequest.has_value(), "Set request encodes");
	const auto decodedRequest = decodeSetRequest(*setRequest);
	harness.require(decodedRequest.has_value(), "Set request decodes");
	harness.expect(decodedRequest->id == request.id
		&& std::bit_cast<uint64_t>(decodedRequest->value) == std::bit_cast<uint64_t>(request.value),
		"Set request round-trips");

	SetReply reply{0.625, u"62.5 %"};
	const auto setReply = encodeSetReply(reply);
	harness.require(setReply.has_value(), "Set reply encodes");
	const auto decodedReply = decodeSetReply(*setReply);
	harness.require(decodedReply.has_value(), "Set reply decodes");
	harness.expect(std::bit_cast<uint64_t>(decodedReply->value) == std::bit_cast<uint64_t>(reply.value)
		&& decodedReply->display == reply.display, "Set reply round-trips");

	harness.expect(decodeListRequest(*encodeListRequest()) && decodeReadRequest(*encodeReadRequest())
		&& decodeCloseRequest(*encodeCloseRequest()) && decodeCloseReply(*encodeCloseReply()),
		"empty request and reply payloads decode");
}

TEST_CASE(EditWireTests, bridgeRepliesSplitWithoutAFrameLength)
{
	using namespace eapo::vst::editbridge;
	const std::vector<uint8_t> bytes = {0x78, 0x56, 0x34, 0x12, 0x41, 0x00, 0xff};
	for (size_t length = 0; length < 4; ++length)
		harness.expectFalse(splitBridgeReply(std::span<const uint8_t>(bytes).first(length)).has_value(),
			"empty and truncated bridge status fields are rejected");
	const auto empty = splitBridgeReply(std::span<const uint8_t>(bytes).first(4));
	harness.require(empty.has_value(), "status alone is a valid bridge reply");
	harness.expectEqual(empty->status, uint32_t{0x12345678}, "bridge status is little-endian");
	harness.expect(empty->payload.empty(), "bridge payload may be empty");
	const auto reply = splitBridgeReply(bytes);
	harness.require(reply.has_value(), "bridge reply with an odd payload splits");
	harness.expect(reply->payload == std::vector<uint8_t>({0x41, 0x00, 0xff}),
		"split keeps every payload byte without assuming a wire-frame length");
	const std::vector<uint8_t> failure = {3, 0, 0, 0, 0x4e, 0, 0x6f, 0};
	const auto failed = splitBridgeReply(failure);
	harness.require(failed.has_value(), "bridge failure splits");
	harness.expect(failed->status == static_cast<uint32_t>(ReplyStatus::PluginFailed)
		&& decodeFailure(failed->payload) == u"No", "bridge failure uses wire failure text");
}

TEST_CASE(EditWireTests, bridgeOpenDecodesHandleAndRawUtf16)
{
	using namespace eapo::vst::editbridge;
	const std::vector<uint8_t> bytes = {
		0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01,
		0x41, 0x00, 0x00, 0xac, 0x3d, 0xd8, 0x00, 0xde
	};
	for (size_t length = 0; length < 8; ++length)
		harness.expectFalse(decodeOpened(std::span<const uint8_t>(bytes).first(length)).has_value(),
			"empty and truncated bridge handles are rejected");
	for (size_t length = 9; length < bytes.size(); length += 2)
		harness.expectFalse(decodeOpened(std::span<const uint8_t>(bytes).first(length)).has_value(),
			"odd bridge name byte counts are rejected");
	const auto emptyName = decodeOpened(std::span<const uint8_t>(bytes).first(8));
	harness.require(emptyName.has_value(), "empty bridge name is valid");
	harness.expect(emptyName->name.empty(), "handle-only payload has an empty name");
	const auto opened = decodeOpened(bytes);
	harness.require(opened.has_value(), "bridge open decodes");
	harness.expectEqual(opened->handle, uint64_t{0x0102030405060708}, "bridge handle is little-endian");
	harness.expect(opened->name == u"A가\U0001f600", "raw UTF-16LE keeps non-ASCII and surrogate pairs");
}

TEST_CASE(EditWireTests, phoneParameterFlags)
{
	using namespace eapo::vst::editbridge;
	for (uint32_t flags = 0; flags < 8; ++flags)
	{
		harness.expect(listedOnPhone(flags) == ((flags & parameterFlagHidden) == 0),
			"only hidden parameters are omitted");
		harness.expect(writableOnPhone(flags) == ((flags & parameterFlagWritable) != 0
			&& (flags & parameterFlagReadOnly) == 0), "read-only overrides writable");
	}
	harness.expect(listedOnPhone(0x80000000) && writableOnPhone(0x80000001),
		"unknown parameter flags do not hide or disable writable rows");
}

TEST_CASE(EditWireTests, bridgeMessageFirstLine)
{
	using namespace eapo::vst::editbridge;
	harness.expect(firstLine(u"Host failed\r\nDetails") == u"Host failed", "CRLF ends the first line");
	harness.expect(firstLine(u"Host failed\nDetails") == u"Host failed", "LF ends the first line");
	harness.expect(firstLine(u"Host failed\rDetails") == u"Host failed", "CR ends the first line");
	harness.expect(firstLine(u" \tHost failed\t ") == u"Host failed", "first line trims blank margins");
	harness.expect(firstLine(u"") == u"The plug-in did not answer.", "empty message has a fallback");
	harness.expect(firstLine(u" \t\v\f\nDetails") == u"The plug-in did not answer.",
		"blank first line has a fallback without exposing details");
	harness.expectEqual(firstLine(std::u16string(200, u'x')).size(), size_t{160}, "default first-line cap");
	harness.expect(firstLine(u"abcdef", 3) == u"abc", "custom first-line cap");
	harness.expect(firstLine(u"", 3) == u"The", "fallback obeys a positive cap");
	harness.expect(firstLine(u"", 0) == u"T", "zero cap still returns a nonempty diagnostic");
	harness.expect(firstLine(u"가각갂", 2) == u"가각", "cap counts UTF-16 units");
}

TEST_CASE(EditWireTests, malformedPayloadsAreRejected)
{
	std::vector<uint8_t> shortFrame(7, 0);
	harness.expectFalse(decodeFrame(shortFrame).has_value(), "truncated frame header is rejected");
	std::vector<uint8_t> missingPayload(8, 0);
	missingPayload[4] = 1;
	harness.expectFalse(decodeFrame(missingPayload).has_value(), "frame shorter than its declared payload is rejected");
	std::vector<uint8_t> trailingPayload(9, 0);
	harness.expectFalse(decodeFrame(trailingPayload).has_value(), "frame longer than its declared payload is rejected");
	std::vector<uint8_t> oversizedHeader(8, 0);
	const uint32_t oversized = maxEditPayload + 1;
	for (unsigned byte = 0; byte < 4; ++byte)
		oversizedHeader[4 + byte] = static_cast<uint8_t>(oversized >> (byte * 8));
	harness.expectFalse(decodeFrameHeader(oversizedHeader).has_value(), "payload over the cap is rejected from its header");

	OpenRequest open{48000.0, 2, 0, u"Library C:\\test.dll"};
	const auto openPayload = encodeOpenRequest(open);
	harness.require(openPayload.has_value(), "valid Open fixture encodes");
	for (size_t length = 0; length < 16; ++length)
		harness.expectFalse(decodeOpenRequest(std::span<const uint8_t>(*openPayload).first(length)).has_value(),
			"truncated Open fixed fields are rejected");
	std::vector<uint8_t> oddOpen = *openPayload;
	oddOpen.pop_back();
	harness.expectFalse(decodeOpenRequest(oddOpen).has_value(), "odd UTF-16 Open text is rejected");

	std::vector<Parameter> one = {{1, 1, 0.5, u"A", u"", u"B"}};
	const auto validList = encodeListReply(one);
	harness.require(validList.has_value(), "valid List fixture encodes");
	std::vector<uint8_t> excessCount = *validList;
	excessCount[0] = 2;
	harness.expectFalse(decodeListReply(excessCount).has_value(), "count exceeding the payload is rejected");
	std::vector<uint8_t> stringPastEnd = *validList;
	stringPastEnd[20] = 0xff;
	stringPastEnd[21] = 0x7f;
	harness.expectFalse(decodeListReply(stringPastEnd).has_value(), "parameter string past the payload is rejected");
	std::vector<uint8_t> truncatedList = *validList;
	truncatedList.pop_back();
	harness.expectFalse(decodeListReply(truncatedList).has_value(), "truncated parameter list is rejected");

	const auto validSet = encodeSetRequest({1, 0.5});
	harness.require(validSet.has_value(), "valid Set fixture encodes");
	for (size_t length = 0; length < validSet->size(); ++length)
		harness.expectFalse(decodeSetRequest(std::span<const uint8_t>(*validSet).first(length)).has_value(),
			"truncated Set request is rejected");
	std::vector<uint8_t> extraSet = *validSet;
	extraSet.push_back(0);
	harness.expectFalse(decodeSetRequest(extraSet).has_value(), "Set request with trailing bytes is rejected");
	const std::vector<uint8_t> oddText = {0x41};
	harness.expectFalse(decodeText(oddText).has_value(), "odd UTF-16 payload is rejected");
	harness.expectFalse(decodeEmptyPayload(oddText), "nonempty Close/List/Read payload is rejected");
}

TEST_CASE(EditWireTests, panelMessagesRoundTrip)
{
	harness.expect(static_cast<uint32_t>(RequestKind::PanelOpen) == 7
		&& static_cast<uint32_t>(RequestKind::PanelExchange) == 8
		&& static_cast<uint32_t>(RequestKind::PanelClose) == 9, "panel request kinds keep their wire numbers");
	harness.expectEqual(editProtocolVersion, uint32_t{1}, "panel requests keep the protocol version");

	const auto open = encodePanelOpenRequest({1.5});
	harness.require(open.has_value(), "PanelOpen request encodes");
	const auto opened = decodePanelOpenRequest(*open);
	harness.expect(opened && opened->scale == 1.5, "PanelOpen scale round-trips");
	const auto size = encodePanelOpenReply({4096, 4000});
	harness.require(size.has_value(), "PanelOpen reply encodes");
	harness.expect(*size == std::vector<uint8_t>({0, 0x10, 0, 0, 0xa0, 0x0f, 0, 0}),
		"panel size is little-endian");
	const auto decodedSize = decodePanelOpenReply(*size);
	harness.expect(decodedSize && decodedSize->width == 4096 && decodedSize->height == 4000,
		"panel size round-trips");

	PanelExchangeRequest request;
	request.waitMs = 250;
	request.knownFrame = 0x0102030405060708;
	request.inputs = {
		{PanelInputType::PointerMove, -5, 7, 0},
		{PanelInputType::PointerDown, 1, 2, 0},
		{PanelInputType::PointerUp, 1, 2, 1},
		{PanelInputType::Wheel, 1, 2, -120},
		{PanelInputType::KeyDown, 0, 0, 1},
		{PanelInputType::KeyUp, 0, 0, 254},
		{PanelInputType::Text, 0, 0, 0xac00}
	};
	const auto exchange = encodePanelExchangeRequest(request);
	harness.require(exchange.has_value(), "PanelExchange request encodes");
	harness.expectEqual(exchange->size(), size_t{16 + 7 * 16}, "each input has four 32-bit fields");
	const auto exchanged = decodePanelExchangeRequest(*exchange);
	harness.require(exchanged.has_value(), "PanelExchange request decodes");
	harness.expect(exchanged->waitMs == 250 && exchanged->knownFrame == 0x0102030405060708
		&& exchanged->inputs == request.inputs, "PanelExchange request round-trips");

	PanelExchangeReply reply;
	reply.width = 4;
	reply.height = 3;
	reply.frame = 9;
	reply.edits = 0xffffffff;
	reply.left = 2;
	reply.top = 1;
	reply.dirtyWidth = 2;
	reply.dirtyHeight = 1;
	reply.pixels = {40, 40, 200, 255, 1, 2, 3, 255};
	const auto encoded = encodePanelExchangeReply(reply);
	harness.require(encoded.has_value(), "PanelExchange reply encodes");
	harness.expectEqual(encoded->size(), size_t{44}, "the pixels follow nine fixed fields");
	const auto decoded = decodePanelExchangeReply(*encoded);
	harness.require(decoded.has_value(), "PanelExchange reply decodes");
	harness.expect(decoded->width == 4 && decoded->height == 3 && decoded->frame == 9
		&& decoded->edits == 0xffffffff && decoded->left == 2 && decoded->top == 1
		&& decoded->dirtyWidth == 2 && decoded->dirtyHeight == 1 && decoded->pixels == reply.pixels,
		"PanelExchange reply round-trips");

	PanelExchangeReply whole;
	whole.width = whole.dirtyWidth = 4096;
	whole.height = whole.dirtyHeight = 4000;
	whole.frame = 1;
	whole.pixels.assign(size_t{4096} * 4000 * 4, 255);
	harness.expect(encodePanelExchangeReply(whole).has_value(), "the largest canvas fits one payload");
	harness.expect(decodePanelCloseRequest(*encodePanelCloseRequest())
		&& decodePanelCloseReply(*encodePanelCloseReply()), "PanelClose has empty payloads");
}

TEST_CASE(EditWireTests, malformedPanelPayloadsAreRejected)
{
	for (double scale : {0.49, 4.01, 0.0, -1.0, std::numeric_limits<double>::infinity(),
		std::numeric_limits<double>::quiet_NaN()})
	{
		harness.expectFalse(encodePanelOpenRequest({scale}).has_value(), "an unusable scale does not encode");
		// A Set request value has the same encoding as the scale.
		auto payload = *encodeSetRequest({0, scale});
		payload.erase(payload.begin(), payload.begin() + 4);
		harness.expectFalse(decodePanelOpenRequest(payload).has_value(), "an unusable scale is rejected");
	}
	const auto rejectsOtherLengths = [&](const std::vector<uint8_t>& valid, auto decode, const char* message) {
		harness.expect(decode(valid), message);
		for (size_t length = 0; length < valid.size(); ++length)
			harness.expectFalse(decode(std::span<const uint8_t>(valid).first(length)), message);
		std::vector<uint8_t> trailing = valid;
		trailing.push_back(0);
		harness.expectFalse(decode(trailing), message);
	};
	rejectsOtherLengths(*encodePanelOpenRequest({1.0}), [](std::span<const uint8_t> bytes) {
		return decodePanelOpenRequest(bytes).has_value(); }, "PanelOpen request accepts its exact length only");
	rejectsOtherLengths(*encodePanelOpenReply({1, 1}), [](std::span<const uint8_t> bytes) {
		return decodePanelOpenReply(bytes).has_value(); }, "PanelOpen reply accepts its exact length only");
	PanelExchangeRequest request;
	request.inputs = {{PanelInputType::PointerDown, 1, 2, 0}};
	const auto validRequest = *encodePanelExchangeRequest(request);
	rejectsOtherLengths(validRequest, [](std::span<const uint8_t> bytes) {
		return decodePanelExchangeRequest(bytes).has_value(); }, "PanelExchange request accepts its exact length only");
	PanelExchangeReply reply;
	reply.width = reply.height = 2;
	reply.frame = 1;
	reply.dirtyWidth = reply.dirtyHeight = 1;
	reply.pixels = {1, 2, 3, 255};
	const auto validReply = *encodePanelExchangeReply(reply);
	rejectsOtherLengths(validReply, [](std::span<const uint8_t> bytes) {
		return decodePanelExchangeReply(bytes).has_value(); }, "PanelExchange reply accepts its exact length only");

	harness.expectFalse(encodePanelOpenReply({0, 1}).has_value(), "an empty panel is refused");
	harness.expectFalse(encodePanelOpenReply({4097, 1}).has_value(), "PanelOpen refuses a panel wider than capture");
	harness.expectFalse(encodePanelOpenReply({1, 4001}).has_value(), "PanelOpen refuses a panel taller than capture");
	harness.expectFalse(decodePanelOpenReply(std::vector<uint8_t>{0, 0x10, 0, 0, 0xa1, 0x0f, 0, 0}).has_value(),
		"a reply that would clip the last row is refused");
	harness.expectFalse(decodePanelOpenReply(std::vector<uint8_t>{0, 0, 0, 0, 1, 0, 0, 0}).has_value(),
		"a zero panel side is rejected");

	const auto changed = [](std::vector<uint8_t> bytes, size_t offset, uint8_t value) {
		bytes[offset] = value;
		return bytes;
	};
	harness.expectFalse(decodePanelExchangeRequest(changed(validRequest, 0, 251)).has_value(),
		"a wait over 250 ms is rejected");
	harness.expectFalse(decodePanelExchangeRequest(changed(validRequest, 12, 2)).has_value(),
		"an input count past the payload is rejected");
	harness.expectFalse(decodePanelExchangeRequest(changed(validRequest, 16, 0)).has_value(),
		"input type 0 is rejected");
	harness.expectFalse(decodePanelExchangeRequest(changed(validRequest, 16, 8)).has_value(),
		"an unknown input type is rejected");
	harness.expectFalse(decodePanelExchangeRequest(changed(validRequest, 28, 2)).has_value(),
		"a third button is rejected");
	request.inputs.assign(257, {PanelInputType::PointerMove, 0, 0, 0});
	harness.expectFalse(encodePanelExchangeRequest(request).has_value(), "257 inputs are refused");
	for (const PanelInput& input : {PanelInput{PanelInputType::PointerMove, 0, 0, 1},
		PanelInput{PanelInputType::KeyDown, 0, 0, 0}, PanelInput{PanelInputType::KeyUp, 0, 0, 255},
		PanelInput{PanelInputType::Text, 0, 0, 0x10000}, PanelInput{PanelInputType::Text, 0, 0, -1}})
	{
		request.inputs = {input};
		harness.expectFalse(encodePanelExchangeRequest(request).has_value(), "an input value out of range is refused");
	}

	harness.expectFalse(decodePanelExchangeReply(changed(validReply, 20, 2)).has_value(),
		"a dirty rectangle past the right edge is rejected");
	harness.expectFalse(decodePanelExchangeReply(changed(validReply, 24, 2)).has_value(),
		"a dirty rectangle past the bottom edge is rejected");
	harness.expectFalse(decodePanelExchangeReply(changed(validReply, 23, 0x80)).has_value(),
		"a negative dirty edge is rejected");
	harness.expectFalse(decodePanelExchangeReply(changed(validReply, 28, 0)).has_value(),
		"a dirty rectangle with one empty side is rejected");
	harness.expectFalse(decodePanelExchangeReply(changed(validReply, 1, 0x10)).has_value(),
		"a canvas wider than 4096 is rejected");
	reply.pixels.pop_back();
	harness.expectFalse(encodePanelExchangeReply(reply).has_value(), "a partial pixel is refused");
}

TEST_CASE(EditWireTests, panelUpdatesRoundTripWithoutPixels)
{
	using namespace eapo::vst::editbridge;
	const PanelUpdate update{4, 3, 0x0102030405060708, 0xffffffff, 2, 1, 2, 1, panelPictureMissed};
	const auto encoded = encodePanelUpdate(update);
	harness.require(encoded.has_value(), "a panel update encodes");
	harness.expect(*encoded == std::vector<uint8_t>({4, 0, 0, 0, 3, 0, 0, 0, 8, 7, 6, 5, 4, 3, 2, 1,
		255, 255, 255, 255, 2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}),
		"the ten fields are little-endian and in order");
	const auto decoded = decodePanelUpdate(*encoded);
	harness.expect(decoded && *decoded == update, "a panel update round-trips");

	for (size_t length = 0; length < encoded->size(); ++length)
		harness.expectFalse(decodePanelUpdate(std::span<const uint8_t>(*encoded).first(length)).has_value(),
			"a truncated panel update is rejected");
	std::vector<uint8_t> trailing = *encoded;
	trailing.push_back(0);
	harness.expectFalse(decodePanelUpdate(trailing).has_value(), "a panel update with trailing bytes is rejected");
	std::vector<uint8_t> unknownFlag = *encoded;
	unknownFlag[36] = 2;
	harness.expectFalse(decodePanelUpdate(unknownFlag).has_value(), "an unknown flag is rejected");
	std::vector<uint8_t> pastEdge = *encoded;
	pastEdge[20] = 3;
	harness.expectFalse(decodePanelUpdate(pastEdge).has_value(), "a rectangle past the canvas is rejected");
	std::vector<uint8_t> negative = *encoded;
	negative[23] = 0x80;
	harness.expectFalse(decodePanelUpdate(negative).has_value(), "a negative edge is rejected");
	PanelUpdate tooWide = update;
	tooWide.width = 4097;
	harness.expectFalse(encodePanelUpdate(tooWide).has_value(), "a canvas wider than 4096 does not encode");
}

TEST_CASE(EditWireTests, pictureCapacityCountsWholeRows)
{
	using eapo::vst::editbridge::panelPictureFits;
	harness.expect(panelPictureFits(2560, 1600, 16384000), "the runtime's desktop fits its own size");
	harness.expectFalse(panelPictureFits(2560, 1600, 16383999), "one byte less does not hold it");
	harness.expectFalse(panelPictureFits(2560, 1601, 16384000), "one row more does not fit");
	harness.expect(panelPictureFits(4096, 1000, 16384000), "a wider canvas with fewer rows fits");
	harness.expectFalse(panelPictureFits(1, 1, 0), "nothing fits an empty picture");
	harness.expectFalse(panelPictureFits(0, 1, 16), "an empty canvas is refused");
	harness.expectFalse(panelPictureFits(0xffffffff, 0xffffffff, 16384000), "sizes whose product wraps do not fit");
}
}

int main()
{
	return test::runAll("EditWireTests");
}
