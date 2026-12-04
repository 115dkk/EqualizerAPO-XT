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
}

int main()
{
	return test::runAll("EditWireTests");
}
