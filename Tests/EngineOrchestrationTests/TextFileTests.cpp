/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <fstream>
#include <iterator>
#include "text/TextFile.h"
#include "Tests/FakeRegistry.h"
#include "EngineOrchestrationTestSupport.h"

namespace
{
class ShortSink final : public text::TextFileSink
{
public:
	size_t write(const char* data, size_t count) override
	{
		bytes.assign(data, (std::min)(count, limit));
		return bytes.size();
	}
	bool close() override { closed = true; return closeResult; }
	size_t limit = 7;
	bool closed = false;
	bool closeResult = true;
	std::string bytes;
};

std::string readBytes(const std::wstring& path)
{
	std::ifstream file(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}
}

TEST_CASE(EngineOrchestrationTests, testTextFilePreservesLegacyBytesAndWritesNamedUnicodeEncodings)
{
	const std::wstring path = testDirectory() + L"\\CheckedText.txt";
	const std::wstring legacy = testDirectory() + L"\\LegacyText.txt";
	{
		std::wofstream file(legacy);
		file << L"Windows Registry Editor Version 5.00\n\n[key]\n\"name\"=\"value\"\n\n";
	}
	const std::string expected = "Windows Registry Editor Version 5.00\r\n\r\n[key]\r\n\"name\"=\"value\"\r\n\r\n";
	harness.expect(readBytes(legacy) == expected, "existing C-locale wofstream writes narrow bytes without BOM and with CRLF");
	harness.expect(text::writeTextFile(path, L"Windows Registry Editor Version 5.00\n\n[key]\n\"name\"=\"value\"\n\n",
		text::FileEncoding::LocaleText), "checked legacy text file closes successfully");
	harness.expect(readBytes(path) == expected, "legacy ASCII export bytes remain identical");
	harness.expect(text::writeTextFile(path, L"A\uAC00\n", text::FileEncoding::Utf8), "UTF-8 file writes successfully");
	harness.expect(readBytes(path) == "A\xEA\xB0\x80\n", "UTF-8 round trip preserves Unicode without BOM");
	harness.expect(text::writeTextFile(path, L"A\uAC00\n", text::FileEncoding::Utf16LeBom), "UTF-16 file writes successfully");
	harness.expect(readBytes(path) == std::string("\xFF\xFE\x41\x00\x00\xAC\x0A\x00", 8), "UTF-16 LE round trip includes BOM");
	DeleteFileW(path.c_str());
	DeleteFileW(legacy.c_str());
}

TEST_CASE(EngineOrchestrationTests, testTextFileReportsShortWritesAndCloseFailures)
{
	ShortSink shortSink;
	harness.expectFalse(text::writeTextFile(shortSink, L"0123456789", text::FileEncoding::Utf8), "partial write is a failure");
	harness.expect(shortSink.bytes == "0123456" && shortSink.closed, "partial destination is closed after seven bytes");
	ShortSink closeFailure;
	closeFailure.limit = 100;
	closeFailure.closeResult = false;
	harness.expectFalse(text::writeTextFile(closeFailure, L"complete", text::FileEncoding::Utf8), "close failure is a failure");
	harness.expect(closeFailure.bytes == "complete" && closeFailure.closed, "close failure follows the complete write");
}

TEST_CASE(EngineOrchestrationTests, testRegistryExportThrowsWhenTheBackupWriteOrCloseFails)
{
	test::FakeRegistry registry;
	const std::wstring key = L"HKEY_LOCAL_MACHINE\\Software\\TestBackup";
	registry.seedString(key, L"effect", L"{1234}");
	for (bool failClose : {false, true})
	{
		ShortSink sink;
		sink.limit = failClose ? 4096 : 7;
		sink.closeResult = !failClose;
		bool threw = false;
		try
		{
			WindowsRegistry::writeExport(registry, key, {L"effect"}, L"backup.reg", &sink);
		}
		catch (const RegistryError& error)
		{
			threw = error.getMessage().find(L"backup.reg") != std::wstring::npos;
		}
		harness.expect(threw, "failed backup write or close throws RegistryError naming the file");
		harness.expect(sink.closed && !sink.bytes.empty(), "export reaches and closes the failing destination");
	}
}
