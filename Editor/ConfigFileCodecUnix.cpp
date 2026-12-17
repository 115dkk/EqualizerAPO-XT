/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "ConfigFileCodec.h"
#include "engine/ConfigurationFileReader.h"
#include "services/logging/Logging.h"
#include <QFile>
#include <QSaveFile>

QList<QString> ConfigFileCodec::decodeLines(const std::string& bytes)
{
	QList<QString> lines;
	for (const auto& line : ConfigurationFileReader::decodeLines(bytes))
		lines.append(QString::fromStdWString(line));
	return lines;
}

QByteArray ConfigFileCodec::encodeLines(const QList<QString>& lines)
{
	QByteArray bytes;
	bool first = true;
	for (const QString& line : lines)
	{
		if (!first)
			bytes.append("\r\n");
		first = false;
		bytes.append(line.toUtf8());
	}
	return bytes;
}

ConfigFileCodec::ReadResult ConfigFileCodec::readConfig(const QString& path)
{
	ReadResult result;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		result.errorMessage = file.errorString();
		return result;
	}
	const QByteArray bytes = file.readAll();
	if (file.error() != QFileDevice::NoError)
	{
		result.errorMessage = file.errorString();
		return result;
	}
	result.lines = decodeLines(bytes.toStdString());
	result.ok = true;
	return result;
}

ConfigFileCodec::WriteResult ConfigFileCodec::writeConfig(const QString& path, const QList<QString>& lines)
{
	WriteResult result;
	const QByteArray bytes = encodeLines(lines);
	result.totalBytes = bytes.size();
	QSaveFile file(path);
	file.setDirectWriteFallback(false);
	const auto logFailure = [&](const wchar_t* stage) {
		LogFStatic(L"[Editor] configuration save failed during %ls for %ls: %ls", stage,
			path.toStdWString().c_str(), result.errorMessage.toStdWString().c_str());
	};
	if (!file.open(QIODevice::WriteOnly))
	{
		result.errorMessage = file.errorString();
		logFailure(L"temporary-file open");
		return result;
	}
	const qint64 written = file.write(bytes);
	result.bytesWritten = written > 0 ? static_cast<unsigned long>(written) : 0;
	if (written != bytes.size())
	{
		result.errorMessage = file.errorString();
		logFailure(L"temporary-file write");
		file.cancelWriting();
		return result;
	}
	result.opened = file.commit();
	if (!result.opened)
	{
		result.errorMessage = file.errorString();
		logFailure(L"atomic commit");
	}
	return result;
}
