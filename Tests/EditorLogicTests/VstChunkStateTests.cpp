/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "Editor/helpers/VstChunkState.h"
#include "Editor/helpers/VstChunkScan.h"
#include "vst/VSTChunkBase64.h"
#include "vst/ChunkBase64.h"

#include <random>

#include <string>

#include <QByteArray>
#include <QString>

#include "EditorLogicTestSupport.h"

namespace
{
// Keep the original Windows implementation independent of the portable decoder.
bool windowsDecode(const std::wstring& encoded, std::vector<char>& decoded)
{
	// CryptStringToBinary accepts even one base64 digit and invents a byte.
	// testStateRestoreFailureIsReported truncates a chunk to that impossible
	// final quantum; report it instead of handing defaults to the plugin
	// (audit #467 TD-36). Unpadded two/three-digit tails remain accepted.
	size_t digits = 0;
	for (wchar_t value : encoded)
	{
		if (value == L'=')
			break;
		if (value != L' ' && value != L'\r' && value != L'\n' && value != L'\t')
			digits++;
	}
	if (digits % 4 == 1)
		return false;
	DWORD requiredSize = 0;
	if (CryptStringToBinaryW(
		encoded.c_str(),
		0,
		CRYPT_STRING_BASE64,
		NULL,
		&requiredSize,
		NULL,
		NULL) != TRUE)
	{
		return false;
	}

	std::vector<char> result(requiredSize);
	DWORD actualSize = requiredSize;
	if (requiredSize != 0 && CryptStringToBinaryW(
		encoded.c_str(),
		0,
		CRYPT_STRING_BASE64,
		reinterpret_cast<BYTE*>(result.data()),
		&actualSize,
		NULL,
		NULL) != TRUE)
	{
		return false;
	}

	result.resize(actualSize);
	decoded = std::move(result);
	return true;
}

void appendU16(QByteArray& bytes, quint16 value)
{
	bytes.append(static_cast<char>(value & 0xFF));
	bytes.append(static_cast<char>((value >> 8) & 0xFF));
}

void appendU32(QByteArray& bytes, quint32 value)
{
	for (int shift = 0; shift < 32; shift += 8)
		bytes.append(static_cast<char>((value >> shift) & 0xFF));
}

void appendU64(QByteArray& bytes, quint64 value)
{
	for (int shift = 0; shift < 64; shift += 8)
		bytes.append(static_cast<char>((value >> shift) & 0xFF));
}

quint32 crc32(const QByteArray& content)
{
	quint32 crc = 0xFFFFFFFFU;
	for (const char byte : content)
	{
		crc ^= static_cast<quint8>(byte);
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ ((crc & 1U) != 0 ? 0xEDB88320U : 0U);
	}
	return ~crc;
}

// streamed: general purpose bit 3, so the local header carries zero CRC and
// sizes and a data descriptor after the data holds them.
QByteArray makeArchive(const QByteArray& name, const QByteArray& content, quint16 dosTime, quint16 dosDate,
	const QByteArray& extra = {}, const QByteArray& prefix = {}, bool streamed = false)
{
	QByteArray bytes = prefix;
	const qsizetype archiveStart = bytes.size();
	const quint32 checksum = crc32(content);
	const quint32 contentSize = static_cast<quint32>(content.size());
	const quint16 nameLength = static_cast<quint16>(name.size());
	const quint16 extraLength = static_cast<quint16>(extra.size());
	const quint16 flags = streamed ? 0x0808 : 0;

	appendU32(bytes, 0x04034B50U);
	appendU16(bytes, 20);
	appendU16(bytes, flags);
	appendU16(bytes, 0);
	appendU16(bytes, dosTime);
	appendU16(bytes, dosDate);
	appendU32(bytes, streamed ? 0 : checksum);
	appendU32(bytes, streamed ? 0 : contentSize);
	appendU32(bytes, streamed ? 0 : contentSize);
	appendU16(bytes, nameLength);
	appendU16(bytes, extraLength);
	bytes.append(name);
	bytes.append(extra);
	bytes.append(content);
	if (streamed)
	{
		appendU32(bytes, 0x08074B50U);
		appendU32(bytes, checksum);
		appendU32(bytes, contentSize);
		appendU32(bytes, contentSize);
	}

	const quint32 centralOffset = static_cast<quint32>(bytes.size() - archiveStart);
	const qsizetype centralStart = bytes.size();
	appendU32(bytes, 0x02014B50U);
	appendU16(bytes, 20);
	appendU16(bytes, 20);
	appendU16(bytes, flags);
	appendU16(bytes, 0);
	appendU16(bytes, dosTime);
	appendU16(bytes, dosDate);
	appendU32(bytes, checksum);
	appendU32(bytes, contentSize);
	appendU32(bytes, contentSize);
	appendU16(bytes, nameLength);
	appendU16(bytes, extraLength);
	appendU16(bytes, 0);
	appendU16(bytes, 0);
	appendU16(bytes, 0);
	appendU32(bytes, 0);
	appendU32(bytes, 0);
	bytes.append(name);
	bytes.append(extra);

	const quint32 centralSize = static_cast<quint32>(bytes.size() - centralStart);
	appendU32(bytes, 0x06054B50U);
	appendU16(bytes, 0);
	appendU16(bytes, 0);
	appendU16(bytes, 1);
	appendU16(bytes, 1);
	appendU32(bytes, centralSize);
	appendU32(bytes, centralOffset);
	appendU16(bytes, 0);
	return bytes;
}

QByteArray extendedTimestampExtra(quint32 modifiedTime)
{
	QByteArray extra;
	appendU16(extra, 0x5455);
	appendU16(extra, 5);
	extra.append(static_cast<char>(1));
	appendU32(extra, modifiedTime);
	return extra;
}

QByteArray ntfsTimestampExtra(quint64 modifiedTime)
{
	QByteArray extra;
	appendU16(extra, 0x000A);
	appendU16(extra, 32);
	appendU32(extra, 0);
	appendU16(extra, 1);
	appendU16(extra, 24);
	appendU64(extra, modifiedTime);
	appendU64(extra, modifiedTime + 1);
	appendU64(extra, modifiedTime + 2);
	return extra;
}

std::wstring encodeChunk(const QByteArray& bytes)
{
	return QString::fromLatin1(bytes.toBase64()).toStdWString();
}
} // namespace

TEST_CASE(EditorLogicTests, testVstChunkDecodingMatchesHost)
{
	const struct
	{
		const wchar_t* encoded;
		bool accepted;
		const char* label;
	} cases[] = {
		{L"VQ==", true, "padded"},
		{L"V Q==", true, "space"},
		{L"VQ==\r\n", true, "CRLF"},
		{L"V\tQ==", true, "tab"},
		{L"VQ", true, "unpadded"},
		{L"VQ=", false, "short padding"},
		{L"VQ===", true, "extra padding"},
		{L"V!Q==", false, "invalid digit"},
		{L"VQ==junk", true, "trailing text"},
		{L"V", false, "single digit"}
	};
	// A complete quantum prefix makes the same tail observable through the
	// public path scanner, including rejection after a recognizable path.
	QByteArray path("C:\\Samples\\room.wav\0", 20);
	while (path.size() % 3 != 0)
		path.append('\0');
	const std::wstring prefix = encodeChunk(path);
	for (const auto& row : cases)
	{
		const std::string label = std::string("host base64 ") + row.label;
		std::vector<char> decoded;
		const bool accepted = vstchunk::decodeBase64(row.encoded, decoded);
		std::vector<uint8_t> portable;
		harness.expectTrue(vstchunk::decodeChunk(row.encoded, portable) == row.accepted
			&& (!row.accepted || portable == std::vector<uint8_t>{'U'}), label + ": portable decoder");
		harness.expectTrue(accepted == row.accepted, label + ": expected host decision");
		harness.expectTrue(!accepted || decoded == std::vector<char>{'U'}, label + ": host bytes are 55");
		harness.expectTrue(vstChunksEquivalent(row.encoded, L"VQ==") == accepted,
			label + ": state comparison uses the host decision and bytes");
		harness.expectFalse(vstChunksEquivalent(row.encoded, L""), label + ": not an empty state");
		harness.expectTrue(vstChunkPathCandidates(row.encoded).isEmpty(), label + ": pathless payload");
		const std::wstring withPath = prefix + row.encoded;
		std::vector<char> pathBytes;
		harness.expectTrue(vstchunk::decodeBase64(withPath, pathBytes) == accepted,
			label + ": complete prefix preserves the host decision");
		const QStringList expected = accepted ? QStringList{QStringLiteral("C:\\Samples\\room.wav")} : QStringList{};
		harness.expectTrue(vstChunkPathCandidates(withPath) == expected,
			label + ": scanner refuses the same malformed chunks as the host");
	}
}

TEST_CASE(EditorLogicTests, portableChunkDecodingMatchesWindowsForEveryPrefix)
{
	std::mt19937 generator(669);
	constexpr std::wstring_view characters = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/-_ \t\r\n  ====!!%\v";
	for (unsigned sample = 0; sample < 512; ++sample)
	{
		std::wstring input;
		for (unsigned length = 0; length <= 16; ++length)
		{
			std::vector<char> windows;
			std::vector<uint8_t> portable;
			const bool accepted = windowsDecode(input, windows);
			harness.expectTrue(vstchunk::decodeChunk(input, portable) == accepted
				&& portable == std::vector<uint8_t>(windows.begin(), windows.end()),
				"Windows chunk verdict and bytes for " + QString::fromStdWString(input).toLatin1().toHex().toStdString());
			input.push_back(characters[generator() % characters.size()]);
		}
	}
}

TEST_CASE(EditorLogicTests, testVstChunkStateIdenticalAndEmptyInputs)
{
	harness.expectTrue(vstChunksEquivalent(L"!!!!", L"!!!!"),
		"identical strings are equivalent even when they are not valid base64");
	harness.expectTrue(vstChunksEquivalent(L"", L""), "two empty strings are equivalent");
	harness.expectFalse(vstChunksEquivalent(L"", encodeChunk(QByteArray("x"))),
		"an empty chunk and a non-empty chunk are not equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStateDosTimestamps)
{
	const std::wstring first = encodeChunk(makeArchive("state.json", "{\"mix\":0.5}", 0x1020, 0x5021));
	const std::wstring second = encodeChunk(makeArchive("state.json", "{\"mix\":0.5}", 0x2841, 0x5862));
	harness.expectTrue(vstChunksEquivalent(first, second),
		"archives that differ only in local and central DOS timestamps are equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStateDataDescriptorArchive)
{
	// The layout read from Kilohearts kHs Delay 2.4.6: one state.json entry
	// written with a data descriptor, and two reads a second apart that differ
	// in the low byte of the DOS time only (it counts two-second steps).
	const std::wstring first = encodeChunk(makeArchive("state.json", "{\"mix\":0.5}", 0x75D5, 0x5D6A, {}, {}, true));
	const std::wstring second = encodeChunk(makeArchive("state.json", "{\"mix\":0.5}", 0x75D6, 0x5D6A, {}, {}, true));
	harness.expectTrue(vstChunksEquivalent(first, second),
		"archives written with a data descriptor that differ only in the DOS time are equivalent");

	const std::wstring changed = encodeChunk(makeArchive("state.json", "{\"mix\":0.7}", 0x75D6, 0x5D6A, {}, {}, true));
	harness.expectFalse(vstChunksEquivalent(first, changed),
		"a changed value of the same length is not equivalent: its CRC in the data descriptor and the central header differs");
}

TEST_CASE(EditorLogicTests, testVstChunkStateExtendedTimestamps)
{
	const std::wstring first = encodeChunk(
		makeArchive("state.json", "same", 0x1020, 0x5021, extendedTimestampExtra(1700000000U)));
	const std::wstring second = encodeChunk(
		makeArchive("state.json", "same", 0x1020, 0x5021, extendedTimestampExtra(1800000000U)));
	harness.expectTrue(vstChunksEquivalent(first, second),
		"archives that differ only in 0x5455 extended timestamps are equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStateNtfsTimestamps)
{
	const std::wstring first = encodeChunk(
		makeArchive("state.json", "same", 0x1020, 0x5021, ntfsTimestampExtra(132000000000000000ULL)));
	const std::wstring second = encodeChunk(
		makeArchive("state.json", "same", 0x1020, 0x5021, ntfsTimestampExtra(133000000000000000ULL)));
	harness.expectTrue(vstChunksEquivalent(first, second),
		"archives that differ only in 0x000A NTFS timestamps are equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStateContentAndNameChanges)
{
	const std::wstring contentA = encodeChunk(makeArchive("state.json", "value-a", 0x1020, 0x5021));
	const std::wstring contentB = encodeChunk(makeArchive("state.json", "value-b", 0x1020, 0x5021));
	harness.expectFalse(vstChunksEquivalent(contentA, contentB),
		"a changed content byte and its changed CRC are not equivalent");

	const std::wstring nameA = encodeChunk(makeArchive("state.json", "same", 0x1020, 0x5021));
	const std::wstring nameB = encodeChunk(makeArchive("state.jsox", "same", 0x1020, 0x5021));
	harness.expectFalse(vstChunksEquivalent(nameA, nameB),
		"entry names of the same length that differ by one letter are not equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStatePrefixedArchive)
{
	const QByteArray prefix(16, static_cast<char>(0x5A));
	const std::wstring first = encodeChunk(makeArchive("state.json", "same", 0x1020, 0x5021, {}, prefix));
	const std::wstring second = encodeChunk(makeArchive("state.json", "same", 0x2841, 0x5862, {}, prefix));
	harness.expectTrue(vstChunksEquivalent(first, second),
		"an archive after a 16-byte VST3-style prefix is equivalent when only ZIP times differ");

	QByteArray changedPrefix = prefix;
	changedPrefix[7] = static_cast<char>(0x5B);
	const std::wstring changed = encodeChunk(makeArchive("state.json", "same", 0x2841, 0x5862, {}, changedPrefix));
	harness.expectFalse(vstChunksEquivalent(first, changed),
		"a changed byte in the prefix before an embedded archive is not equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStateNonZipAndLengthChanges)
{
	harness.expectFalse(vstChunksEquivalent(encodeChunk("plain-a"), encodeChunk("plain-b")),
		"equal-length non-ZIP bytes that differ are not equivalent");
	harness.expectFalse(vstChunksEquivalent(encodeChunk("short"), encodeChunk("longer")),
		"decoded buffers of different lengths are not equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStateInvalidBase64)
{
	harness.expectFalse(vstChunksEquivalent(L"!!!!", encodeChunk("valid")),
		"an invalid base64 string and a valid base64 string are not equivalent");
}

TEST_CASE(EditorLogicTests, testVstChunkStateTruncatedHeader)
{
	QByteArray first("prefix");
	appendU32(first, 0x04034B50U);
	first.append("abcde", 5);
	QByteArray second = first;
	second[second.size() - 1] = 'f';
	harness.expectFalse(vstChunksEquivalent(encodeChunk(first), encodeChunk(second)),
		"a differing byte in a truncated local header remains significant without out-of-range access");
}
