/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <QDir>
#include <QFile>
#include <cstdio>
#include "Editor/ConfigFileCodec.h"
#include "filters/VSTPluginCommand.h"

// Native Android command-line test: no Activity, installation or display needed.
int main(int argc, char** argv)
{
	if (argc != 2)
		return 2;
	const QDir directory(QString::fromUtf8(argv[1]));
	if (!directory.exists())
		return 2;
	int failures = 0;
	const auto check = [&failures](bool ok, const char* message) {
		if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); ++failures; }
	};
	const QList<QString> lines{QStringLiteral("# 한글 日本語 français"), QString(), QStringLiteral("Preamp: -3 dB")};
	const QString path = directory.filePath(QStringLiteral("구성-é.txt"));
	const auto write = ConfigFileCodec::writeConfig(path, lines);
	check(write.opened && write.bytesWritten == write.totalBytes, "UTF-8 config write completes");
	const auto read = ConfigFileCodec::readConfig(path);
	check(read.ok && read.lines == lines, "Unicode path and contents round-trip");
	const QByteArray encoded = ConfigFileCodec::encodeLines(lines);
	check(encoded.contains("\r\n") && !encoded.startsWith("\xef\xbb\xbf"), "Windows-compatible CRLF UTF-8 encoding");
	check(!ConfigFileCodec::readConfig(directory.filePath(QStringLiteral("missing.txt"))).ok, "missing file reports failure");
	check(!ConfigFileCodec::writeConfig(directory.filePath(QStringLiteral("missing/config.txt")), lines).opened, "missing parent reports failure");
	check(!ConfigFileCodec::writeConfig(directory.absolutePath(), lines).opened, "directory cannot be overwritten as config");
	check(ConfigFileCodec::readConfig(path).lines == lines, "failed save does not change existing config");
	QFile::remove(path);
	for (const std::wstring& input : {
		std::wstring(L"Library \"fake plugin.dll\" ChunkData \"QUJDREVGR0g=\""),
		std::wstring(L"Library fake.dll Gain 0.5 Mix 0.25 Width 1"),
		std::wstring(L"Library fake.vst3 Input 5.1 InputChannels L,R,C,-,SL,SR Output 5.1 OutputChannels L,R,C,LFE,RL,RR Gain 0.5")})
	{
		const auto parsed = VSTPluginCommand::parse(input);
		const auto reloaded = VSTPluginCommand::parse(L"Library \""
			+ VSTPluginCommand::extractLibraryReference(input) + L"\"" + parsed.serialize());
		check(parsed.valid && reloaded.valid, "VST command parses without a host");
		check(parsed.chunkData == reloaded.chunkData && parsed.paramMap == reloaded.paramMap
			&& parsed.inputChannels == reloaded.inputChannels && parsed.outputChannels == reloaded.outputChannels,
			"VST saved state and channel fill survive serialization");
	}
	std::printf("Android codec tests: %d failure(s)\n", failures);
	return failures == 0 ? 0 : 1;
}
